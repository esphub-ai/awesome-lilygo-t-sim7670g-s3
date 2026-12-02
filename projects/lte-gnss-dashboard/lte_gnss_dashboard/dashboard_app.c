#include "dashboard_core.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "eh_agent.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "lte_gnss_dash";

/* LILYGO T-SIM7670G-S3-Standard (H802) pin definitions */
#define H802_MODEM_UART         UART_NUM_1
#define H802_MODEM_TX_PIN       GPIO_NUM_4
#define H802_MODEM_RX_PIN       GPIO_NUM_5
#define H802_MODEM_RING_PIN     GPIO_NUM_6
#define H802_MODEM_DTR_PIN      GPIO_NUM_7
#define H802_MODEM_PWRKEY_PIN   GPIO_NUM_46
#define H802_POWER_SAVE_PIN     GPIO_NUM_42
#define H802_MODEM_BAUD         115200

/* ADC channels: GPIO8 = ADC1_CH7 (Battery /2), GPIO18 = ADC2_CH7 (Solar /2) */
#define H802_BAT_ADC_CHANNEL    ADC_CHANNEL_7
#define H802_SOLAR_ADC_CHANNEL  ADC_CHANNEL_7

static dashboard_state_t s_state;
static SemaphoreHandle_t s_state_mu = NULL;
static SemaphoreHandle_t s_uart_mu = NULL;
static adc_oneshot_unit_handle_t s_adc1 = NULL;
static adc_cali_handle_t s_adc1_cali = NULL;

static void h802_gpio_init(void)
{
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << H802_POWER_SAVE_PIN) |
                        (1ULL << H802_MODEM_DTR_PIN) |
                        (1ULL << H802_MODEM_PWRKEY_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out_cfg);

    /* TPS63020 Power Save HIGH = max power capability for LTE TX bursts */
    gpio_set_level(H802_POWER_SAVE_PIN, 1);
    /* DTR LOW keeps modem awake */
    gpio_set_level(H802_MODEM_DTR_PIN, 0);
    gpio_set_level(H802_MODEM_PWRKEY_PIN, 0);

    gpio_config_t in_cfg = {
        .pin_bit_mask = (1ULL << H802_MODEM_RING_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in_cfg);
}

static void h802_uart_init(void)
{
    const uart_config_t cfg = {
        .baud_rate = H802_MODEM_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(H802_MODEM_UART, 2048, 512, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(H802_MODEM_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(H802_MODEM_UART,
                                 H802_MODEM_TX_PIN,
                                 H802_MODEM_RX_PIN,
                                 UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
}

static void h802_adc_init(void)
{
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    if (adc_oneshot_new_unit(&unit_cfg, &s_adc1) != ESP_OK) {
        s_adc1 = NULL;
        return;
    }
    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    adc_oneshot_config_channel(s_adc1, H802_BAT_ADC_CHANNEL, &ch_cfg);

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = H802_BAT_ADC_CHANNEL,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_adc1_cali) != ESP_OK) {
        s_adc1_cali = NULL;
    }
#endif
}

static int h802_read_battery_adc_mv(void)
{
    if (!s_adc1) {
        return 0;
    }
    int sum = 0;
    int valid = 0;
    for (int i = 0; i < 4; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_adc1, H802_BAT_ADC_CHANNEL, &raw) == ESP_OK) {
            sum += raw;
            valid++;
        }
    }
    if (valid == 0) {
        return 0;
    }
    int avg = sum / valid;
    int mv = 0;
    if (s_adc1_cali && adc_cali_raw_to_voltage(s_adc1_cali, avg, &mv) == ESP_OK) {
        return mv * 2; /* 100k/100k resistor divider */
    }
    return (avg * 3100 / 4095) * 2;
}

static bool modem_send_at(const char *cmd, char *resp, size_t resp_len, uint32_t timeout_ms)
{
    if (!cmd || !resp || resp_len == 0) {
        return false;
    }
    resp[0] = '\0';

    if (xSemaphoreTake(s_uart_mu, pdMS_TO_TICKS(5000)) != pdTRUE) {
        snprintf(resp, resp_len, "ERROR: UART busy");
        return false;
    }

    uart_flush_input(H802_MODEM_UART);
    uart_write_bytes(H802_MODEM_UART, cmd, strlen(cmd));
    uart_write_bytes(H802_MODEM_UART, "\r\n", 2);

    size_t total = 0;
    int64_t deadline = esp_timer_get_time() + ((int64_t)timeout_ms * 1000LL);
    bool done = false;
    bool ok = false;

    while (esp_timer_get_time() < deadline && total + 1 < resp_len) {
        uint8_t chunk[128];
        int n = uart_read_bytes(H802_MODEM_UART, chunk, sizeof(chunk), pdMS_TO_TICKS(50));
        if (n > 0) {
            size_t copy = (size_t)n;
            if (total + copy >= resp_len) {
                copy = resp_len - 1 - total;
            }
            memcpy(resp + total, chunk, copy);
            total += copy;
            resp[total] = '\0';

            if (strstr(resp, "\r\nOK\r\n") != NULL || strcmp(resp, "OK\r\n") == 0) {
                ok = true;
                done = true;
                break;
            }
            if (strstr(resp, "\r\nERROR\r\n") != NULL || strstr(resp, "+CME ERROR:") != NULL ||
                strstr(resp, "+CMS ERROR:") != NULL) {
                ok = false;
                done = true;
                break;
            }
        }
    }

    xSemaphoreGive(s_uart_mu);
    if (!done && total == 0) {
        snprintf(resp, resp_len, "TIMEOUT");
    }
    return ok;
}

static bool h802_modem_ensure_awake(void)
{
    char buf[128];
    for (int i = 0; i < 3; i++) {
        if (modem_send_at("AT", buf, sizeof(buf), 400)) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(150));
    }

    ESP_LOGI(TAG, "Modem not responding, pulsing PWRKEY (GPIO %d)...", H802_MODEM_PWRKEY_PIN);
    gpio_set_level(H802_MODEM_PWRKEY_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(H802_MODEM_PWRKEY_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(1000));
    gpio_set_level(H802_MODEM_PWRKEY_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(3000));

    for (int i = 0; i < 8; i++) {
        if (modem_send_at("AT", buf, sizeof(buf), 500)) {
            modem_send_at("ATE0", buf, sizeof(buf), 500);
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    return false;
}

static void refresh_system_and_wifi(dashboard_state_t *st)
{
    st->uptime_sec = (uint32_t)(esp_timer_get_time() / 1000000ULL);
    st->free_heap_bytes = (uint32_t)esp_get_free_heap_size();
    st->free_psram_bytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    st->esphub_connected = eh_connected();
    st->adc_bat_mv = h802_read_battery_adc_mv();

    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        snprintf(st->wifi_ssid, sizeof(st->wifi_ssid), "%.*s", 32, (const char *)ap.ssid);
    }

    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (sta) {
        esp_netif_ip_info_t ip;
        if (esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr != 0) {
            snprintf(st->wifi_ip, sizeof(st->wifi_ip), IPSTR, IP2STR(&ip.ip));
        }
    }
}

static void poll_modem_once(bool fetch_identity)
{
    char resp[512];
    bool alive = modem_send_at("AT", resp, sizeof(resp), 500);

    dashboard_state_t snap;
    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    snap = s_state;
    xSemaphoreGive(s_state_mu);

    snap.modem_online = alive;
    if (alive) {
        if (fetch_identity) {
            modem_send_at("ATE0", resp, sizeof(resp), 500);
            if (modem_send_at("AT+CGMM", resp, sizeof(resp), 800)) {
                dashboard_parse_cgmm(&snap, resp);
            }
            if (modem_send_at("AT+CGMR", resp, sizeof(resp), 800)) {
                dashboard_parse_cgmr(&snap, resp);
            }
            if (modem_send_at("AT+CGSN", resp, sizeof(resp), 800)) {
                dashboard_parse_cgsn(&snap, resp);
            }
            if (modem_send_at("AT+CICCID", resp, sizeof(resp), 800)) {
                dashboard_parse_ciccid(&snap, resp);
            }
        }
        modem_send_at("AT+CPIN?", resp, sizeof(resp), 800);
        dashboard_parse_cpin(&snap, resp);

        if (modem_send_at("AT+COPS?", resp, sizeof(resp), 1000)) {
            dashboard_parse_cops(&snap, resp);
        }
        if (modem_send_at("AT+CSQ", resp, sizeof(resp), 800)) {
            dashboard_parse_csq(&snap, resp);
        }
        if (modem_send_at("AT+CPSI?", resp, sizeof(resp), 1000)) {
            dashboard_parse_cpsi(&snap, resp);
        }
        if (modem_send_at("AT+CBC", resp, sizeof(resp), 800)) {
            dashboard_parse_cbc(&snap, resp);
        }
        if (snap.gnss_powered) {
            if (modem_send_at("AT+CGNSSINFO", resp, sizeof(resp), 1000)) {
                dashboard_parse_cgnssinfo(&snap, resp);
            }
        }
    }

    refresh_system_and_wifi(&snap);

    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    s_state = snap;
    xSemaphoreGive(s_state_mu);
}

static void apply_gnss_action(const char *action)
{
    char resp[256];
    if (!action) {
        return;
    }

    bool ant_on = false;
    bool gnss_on = false;
    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    ant_on = s_state.gnss_ant_power;
    gnss_on = s_state.gnss_powered;
    xSemaphoreGive(s_state_mu);

    if (strcmp(action, "on") == 0) {
        /* H802 requires modem GPIO1 HIGH for active GPS antenna power */
        modem_send_at("AT+CGDRT=1,1", resp, sizeof(resp), 800);
        if (modem_send_at("AT+CGSETV=1,1", resp, sizeof(resp), 800)) {
            ant_on = true;
        }
        if (modem_send_at("AT+CGNSSPWR=1", resp, sizeof(resp), 2000)) {
            gnss_on = true;
        }
    } else if (strcmp(action, "ant_on") == 0) {
        modem_send_at("AT+CGDRT=1,1", resp, sizeof(resp), 800);
        if (modem_send_at("AT+CGSETV=1,1", resp, sizeof(resp), 800)) {
            ant_on = true;
        }
    } else if (strcmp(action, "ant_off") == 0) {
        modem_send_at("AT+CGDRT=1,1", resp, sizeof(resp), 800);
        if (modem_send_at("AT+CGSETV=1,0", resp, sizeof(resp), 800)) {
            ant_on = false;
        }
    } else if (strcmp(action, "off") == 0) {
        modem_send_at("AT+CGNSSPWR=0", resp, sizeof(resp), 1500);
        modem_send_at("AT+CGDRT=1,1", resp, sizeof(resp), 800);
        modem_send_at("AT+CGSETV=1,0", resp, sizeof(resp), 800);
        gnss_on = false;
        ant_on = false;
    }

    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    s_state.gnss_ant_power = ant_on;
    s_state.gnss_powered = gnss_on;
    if (!gnss_on) {
        s_state.gnss_fix_mode = 0;
    }
    xSemaphoreGive(s_state_mu);
}

/* ---- HTTP Server handlers ---- */

static esp_err_t http_index_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, dashboard_index_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_status_get(httpd_req_t *req)
{
    dashboard_state_t snap;
    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    refresh_system_and_wifi(&s_state);
    snap = s_state;
    xSemaphoreGive(s_state_mu);

    char *json = malloc(2048);
    if (!json) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    }
    dashboard_build_status_json(&snap, json, 2048);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return err;
}

static esp_err_t http_at_post(httpd_req_t *req)
{
    char cmd[128] = {0};
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(cmd)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid AT command length");
    }
    int received = httpd_req_recv(req, cmd, len);
    if (received <= 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Failed to read AT command");
    }
    cmd[received] = '\0';
    while (received > 0 && (cmd[received - 1] == '\r' || cmd[received - 1] == '\n' || cmd[received - 1] == ' ')) {
        cmd[--received] = '\0';
    }

    char resp[512];
    bool ok = modem_send_at(cmd, resp, sizeof(resp), 2000);

    char *json = malloc(1536);
    if (!json) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    }
    dashboard_build_at_json(cmd, ok, resp, json, 1536);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return err;
}

static esp_err_t http_gnss_post(httpd_req_t *req)
{
    char action[32] = {0};
    int len = req->content_len;
    if (len > 0 && len < (int)sizeof(action)) {
        int r = httpd_req_recv(req, action, len);
        if (r > 0) {
            action[r] = '\0';
        }
    }
    apply_gnss_action(action);
    return http_status_get(req);
}

static void reboot_to_bootloader_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(350));
    esp_err_t err = eh_enter_bootloader();
    ESP_LOGE(TAG, "eh_enter_bootloader failed: %s", esp_err_to_name(err));
    vTaskDelete(NULL);
}

static esp_err_t http_bootloader_post(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"message\":\"Rebooting into EspHub Bootloader...\"}", HTTPD_RESP_USE_STRLEN);
    xTaskCreate(reboot_to_bootloader_task, "eh_boot", 3072, NULL, 5, NULL);
    return ESP_OK;
}

static void start_http_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.max_uri_handlers = 8;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }

    const httpd_uri_t uris[] = {
        { .uri = "/", .method = HTTP_GET, .handler = http_index_get },
        { .uri = "/api/status", .method = HTTP_GET, .handler = http_status_get },
        { .uri = "/api/at", .method = HTTP_POST, .handler = http_at_post },
        { .uri = "/api/gnss", .method = HTTP_POST, .handler = http_gnss_post },
        { .uri = "/api/bootloader", .method = HTTP_POST, .handler = http_bootloader_post },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(server, &uris[i]);
    }
    ESP_LOGI(TAG, "Dashboard HTTP server listening on port %d", config.server_port);
}

/* ---- EspHub remote commands ---- */

static int cmd_modem(int argc, char **argv, eh_out_t *out)
{
    (void)argc;
    (void)argv;
    dashboard_state_t snap;
    xSemaphoreTake(s_state_mu, portMAX_DELAY);
    refresh_system_and_wifi(&s_state);
    snap = s_state;
    xSemaphoreGive(s_state_mu);

    eh_outf(out,
            "board=%s ip=http://%s/ modem=%s (%s)\n"
            "sim=%s op=%s tech=%s csq=%d (%d dBm) cpsi=%s/%s %s\n"
            "gnss=%s ant=%s fix=%d lat=%.6f lon=%.6f sats=%d/%d/%d/%d\n"
            "vbat_modem=%dmV vbat_adc=%dmV\n",
            snap.board_id, snap.wifi_ip,
            snap.modem_online ? snap.modem_model : "offline", snap.modem_revision,
            snap.sim_status, snap.operator_name, snap.access_tech,
            snap.csq_raw, snap.rssi_dbm, snap.cpsi_mode, snap.cpsi_state, snap.cpsi_band,
            snap.gnss_powered ? "on" : "off", snap.gnss_ant_power ? "on" : "off",
            snap.gnss_fix_mode, snap.gnss_lat, snap.gnss_lon,
            snap.gnss_sats_gps, snap.gnss_sats_bds, snap.gnss_sats_glonass, snap.gnss_sats_galileo,
            snap.modem_vbat_mv, snap.adc_bat_mv);
    return 0;
}

static int cmd_at(int argc, char **argv, eh_out_t *out)
{
    if (argc < 2) {
        eh_outf(out, "usage: at <AT_COMMAND>\n");
        return 1;
    }
    char cmd[128] = {0};
    size_t pos = 0;
    for (int i = 1; i < argc && pos + 2 < sizeof(cmd); i++) {
        if (i > 1) {
            cmd[pos++] = ' ';
        }
        pos += (size_t)snprintf(cmd + pos, sizeof(cmd) - pos, "%s", argv[i]);
    }
    char resp[512];
    bool ok = modem_send_at(cmd, resp, sizeof(resp), 2000);
    eh_outf(out, "%s\n", resp);
    return ok ? 0 : 1;
}

static int cmd_gnss(int argc, char **argv, eh_out_t *out)
{
    if (argc < 2) {
        eh_outf(out, "usage: gnss <on|off|ant_on|ant_off>\n");
        return 1;
    }
    apply_gnss_action(argv[1]);
    eh_outf(out, "gnss action '%s' applied\n", argv[1]);
    return 0;
}

static void modem_poll_task(void *arg)
{
    (void)arg;
    bool awake = h802_modem_ensure_awake();
    ESP_LOGI(TAG, "SIM7670G boot check: %s", awake ? "online" : "not responding");

    poll_modem_once(true);
    uint32_t tick = 0;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        tick++;
        poll_modem_once((tick % 30) == 0);

        if ((tick % 6) == 0 && eh_connected()) {
            dashboard_state_t snap;
            xSemaphoreTake(s_state_mu, portMAX_DELAY);
            snap = s_state;
            xSemaphoreGive(s_state_mu);

            char evt[384];
            snprintf(evt, sizeof(evt),
                     "{\"modem_online\":%s,\"sim\":\"%s\",\"csq\":%d,\"vbat_mv\":%d,\"gnss_fix\":%d,\"ip\":\"%s\"}",
                     snap.modem_online ? "true" : "false", snap.sim_status,
                     snap.csq_raw, snap.modem_vbat_mv ? snap.modem_vbat_mv : snap.adc_bat_mv,
                     snap.gnss_fix_mode, snap.wifi_ip);
            eh_event("modem_status", evt);
        }
    }
}

void lte_gnss_dashboard_start(void)
{
    s_state_mu = xSemaphoreCreateMutex();
    s_uart_mu = xSemaphoreCreateMutex();
    dashboard_state_init(&s_state);

    h802_gpio_init();
    h802_uart_init();
    h802_adc_init();

    eh_cmd_register("modem", "Show SIM7670G cellular/GNSS/power status", cmd_modem);
    eh_cmd_register("at", "Send raw AT command to SIM7670G", cmd_at);
    eh_cmd_register("gnss", "Control SIM7670G GNSS & H802 antenna (on|off|ant_on|ant_off)", cmd_gnss);

    start_http_server();
    xTaskCreate(modem_poll_task, "modem_poll", 6144, NULL, 5, NULL);
}
