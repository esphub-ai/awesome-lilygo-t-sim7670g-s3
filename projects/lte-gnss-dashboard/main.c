#include "eh_agent.h"
#include "esp_err.h"
#include "esp_log.h"

void lte_gnss_dashboard_start(void);

void app_main(void)
{
    ESP_ERROR_CHECK(eh_agent_start());

    /* Enable EspHub on-demand reverse HTTP tunnel (https://<slug>.esphub.sh -> 127.0.0.1:80)
     * before Wi-Fi connects so the initial Hub hello advertises tunnel capability. */
    eh_tunnel_config_t tunnel_cfg = EH_TUNNEL_CONFIG_DEFAULT();
    tunnel_cfg.local_port = 80;
    tunnel_cfg.max_streams = 3;
    esp_err_t terr = eh_tunnel_enable(&tunnel_cfg);
    if (terr != ESP_OK) {
        ESP_LOGW("main", "eh_tunnel_enable failed (%s); continuing LAN-only", esp_err_to_name(terr));
    }

    lte_gnss_dashboard_start();
    ESP_ERROR_CHECK(eh_manage_wifi());
}
