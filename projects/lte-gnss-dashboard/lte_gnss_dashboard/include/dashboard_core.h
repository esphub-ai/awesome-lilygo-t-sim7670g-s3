#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char board_id[48];
    char wifi_ssid[36];
    char wifi_ip[20];
    bool esphub_connected;
    uint32_t uptime_sec;
    uint32_t free_heap_bytes;
    uint32_t free_psram_bytes;

    bool modem_online;
    char modem_model[48];
    char modem_revision[64];
    char imei[24];
    char iccid[28];

    char sim_status[32];
    char operator_name[48];
    char access_tech[24];
    int csq_raw;
    int rssi_dbm;
    int signal_pct;
    char cpsi_mode[24];
    char cpsi_state[24];
    char cpsi_band[32];
    int rsrp_dbm;
    int rsrq_db;

    bool gnss_powered;
    bool gnss_ant_power;
    int gnss_fix_mode; /* 0=none, 2=2D, 3=3D */
    int gnss_sats_gps;
    int gnss_sats_glonass;
    int gnss_sats_bds;
    int gnss_sats_galileo;
    double gnss_lat;
    double gnss_lon;
    double gnss_alt_m;
    double gnss_speed_kn;
    char gnss_utc[32];

    int modem_vbat_mv;
    int adc_bat_mv;
    int adc_solar_mv;
    bool psm_high_power;
} dashboard_state_t;

void dashboard_state_init(dashboard_state_t *st);

void dashboard_parse_cgmm(dashboard_state_t *st, const char *resp);
void dashboard_parse_cgmr(dashboard_state_t *st, const char *resp);
void dashboard_parse_cgsn(dashboard_state_t *st, const char *resp);
void dashboard_parse_cpin(dashboard_state_t *st, const char *resp);
void dashboard_parse_ciccid(dashboard_state_t *st, const char *resp);
void dashboard_parse_cops(dashboard_state_t *st, const char *resp);
void dashboard_parse_csq(dashboard_state_t *st, const char *resp);
void dashboard_parse_cpsi(dashboard_state_t *st, const char *resp);
void dashboard_parse_cbc(dashboard_state_t *st, const char *resp);
void dashboard_parse_cgnssinfo(dashboard_state_t *st, const char *resp);

size_t dashboard_build_status_json(const dashboard_state_t *st, char *buf, size_t buf_len);
size_t dashboard_build_at_json(const char *cmd, bool ok, const char *resp, char *buf, size_t buf_len);

extern const char dashboard_index_html[];

#ifdef __cplusplus
}
#endif
