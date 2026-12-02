#include "dashboard_core.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_trimmed_line(char *dst, size_t dst_len, const char *src)
{
    if (!dst || dst_len == 0) {
        return;
    }
    dst[0] = '\0';
    if (!src) {
        return;
    }

    const char *p = src;
    while (*p) {
        while (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *line_start = p;
        while (*p && *p != '\r' && *p != '\n') {
            p++;
        }
        size_t len = (size_t)(p - line_start);
        while (len > 0 && (line_start[len - 1] == ' ' || line_start[len - 1] == '\t')) {
            len--;
        }
        if (len == 0) {
            continue;
        }
        if ((len == 2 && strncmp(line_start, "OK", 2) == 0) ||
            (len == 5 && strncmp(line_start, "ERROR", 5) == 0) ||
            (len >= 3 && strncmp(line_start, "AT+", 3) == 0) ||
            (len == 2 && strncmp(line_start, "AT", 2) == 0)) {
            continue;
        }
        if (len >= dst_len) {
            len = dst_len - 1;
        }
        memcpy(dst, line_start, len);
        dst[len] = '\0';
        return;
    }
}

static const char *find_tag_value(const char *resp, const char *tag)
{
    if (!resp || !tag) {
        return NULL;
    }
    const char *p = strstr(resp, tag);
    if (!p) {
        return NULL;
    }
    p += strlen(tag);
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

static size_t json_escape_into(char *dst, size_t dst_len, const char *src)
{
    size_t out = 0;
    if (!dst || dst_len == 0) {
        return 0;
    }
    if (!src) {
        dst[0] = '\0';
        return 0;
    }
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        const char *esc = NULL;
        char tmp[8];
        if (*p == '"') {
            esc = "\\\"";
        } else if (*p == '\\') {
            esc = "\\\\";
        } else if (*p == '\n') {
            esc = "\\n";
        } else if (*p == '\r') {
            esc = "\\r";
        } else if (*p == '\t') {
            esc = "\\t";
        } else if (*p < 0x20) {
            snprintf(tmp, sizeof(tmp), "\\u%04x", *p);
            esc = tmp;
        }

        if (esc) {
            size_t elen = strlen(esc);
            if (out + elen + 1 >= dst_len) {
                break;
            }
            memcpy(dst + out, esc, elen);
            out += elen;
        } else {
            if (out + 2 >= dst_len) {
                break;
            }
            dst[out++] = (char)*p;
        }
    }
    dst[out] = '\0';
    return out;
}

static double nmea_to_decimal(const char *field, char hemi)
{
    if (!field || field[0] == '\0') {
        return 0.0;
    }
    double raw = strtod(field, NULL);
    int deg = (int)(raw / 100.0);
    double mins = raw - (deg * 100.0);
    double dec = (double)deg + (mins / 60.0);
    if (hemi == 'S' || hemi == 'W') {
        dec = -dec;
    }
    return dec;
}

void dashboard_state_init(dashboard_state_t *st)
{
    memset(st, 0, sizeof(*st));
    snprintf(st->board_id, sizeof(st->board_id), "lilygo/t-sim7670g-s3-standard");
    snprintf(st->wifi_ssid, sizeof(st->wifi_ssid), "--");
    snprintf(st->wifi_ip, sizeof(st->wifi_ip), "0.0.0.0");
    snprintf(st->modem_model, sizeof(st->modem_model), "Probing...");
    snprintf(st->modem_revision, sizeof(st->modem_revision), "--");
    snprintf(st->imei, sizeof(st->imei), "--");
    snprintf(st->iccid, sizeof(st->iccid), "--");
    snprintf(st->sim_status, sizeof(st->sim_status), "UNKNOWN");
    snprintf(st->operator_name, sizeof(st->operator_name), "--");
    snprintf(st->access_tech, sizeof(st->access_tech), "--");
    snprintf(st->cpsi_mode, sizeof(st->cpsi_mode), "NO SERVICE");
    snprintf(st->cpsi_state, sizeof(st->cpsi_state), "--");
    snprintf(st->cpsi_band, sizeof(st->cpsi_band), "--");
    snprintf(st->gnss_utc, sizeof(st->gnss_utc), "--");
    st->csq_raw = 99;
    st->rssi_dbm = -113;
    st->rsrp_dbm = 0;
    st->rsrq_db = 0;
    st->psm_high_power = true;
}

void dashboard_parse_cgmm(dashboard_state_t *st, const char *resp)
{
    char line[48];
    copy_trimmed_line(line, sizeof(line), resp);
    if (line[0] != '\0') {
        snprintf(st->modem_model, sizeof(st->modem_model), "%s", line);
        st->modem_online = true;
    }
}

void dashboard_parse_cgmr(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CGMR:");
    char line[64];
    copy_trimmed_line(line, sizeof(line), v ? v : resp);
    if (line[0] != '\0') {
        snprintf(st->modem_revision, sizeof(st->modem_revision), "%s", line);
    }
}

void dashboard_parse_cgsn(dashboard_state_t *st, const char *resp)
{
    char line[24];
    copy_trimmed_line(line, sizeof(line), resp);
    if (strlen(line) >= 14 && isdigit((unsigned char)line[0])) {
        snprintf(st->imei, sizeof(st->imei), "%s", line);
    }
}

void dashboard_parse_cpin(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CPIN:");
    if (v) {
        char line[32];
        copy_trimmed_line(line, sizeof(line), v);
        if (line[0] != '\0') {
            snprintf(st->sim_status, sizeof(st->sim_status), "%s", line);
            return;
        }
    }
    if (resp && (strstr(resp, "SIM not inserted") || strstr(resp, "+CME ERROR: 10") || strstr(resp, "ERROR"))) {
        snprintf(st->sim_status, sizeof(st->sim_status), "NOT INSERTED");
    }
}

void dashboard_parse_ciccid(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+ICCID:");
    if (!v) {
        v = find_tag_value(resp, "+CICCID:");
    }
    if (v) {
        char line[28];
        copy_trimmed_line(line, sizeof(line), v);
        if (strlen(line) >= 15) {
            snprintf(st->iccid, sizeof(st->iccid), "%s", line);
        }
    }
}

void dashboard_parse_cops(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+COPS:");
    if (!v) {
        return;
    }
    const char *q1 = strchr(v, '"');
    if (!q1) {
        snprintf(st->operator_name, sizeof(st->operator_name), "Searching...");
        snprintf(st->access_tech, sizeof(st->access_tech), "--");
        return;
    }
    const char *q2 = strchr(q1 + 1, '"');
    if (!q2) {
        return;
    }
    size_t len = (size_t)(q2 - (q1 + 1));
    if (len >= sizeof(st->operator_name)) {
        len = sizeof(st->operator_name) - 1;
    }
    memcpy(st->operator_name, q1 + 1, len);
    st->operator_name[len] = '\0';

    const char *comma = strchr(q2, ',');
    if (comma) {
        int act = atoi(comma + 1);
        switch (act) {
        case 0:
            snprintf(st->access_tech, sizeof(st->access_tech), "GSM");
            break;
        case 2:
            snprintf(st->access_tech, sizeof(st->access_tech), "UTRAN");
            break;
        case 7:
            snprintf(st->access_tech, sizeof(st->access_tech), "LTE Cat-1");
            break;
        case 8:
            snprintf(st->access_tech, sizeof(st->access_tech), "Cat-M");
            break;
        case 9:
            snprintf(st->access_tech, sizeof(st->access_tech), "NB-IoT");
            break;
        default:
            snprintf(st->access_tech, sizeof(st->access_tech), "AcT %d", act);
            break;
        }
    }
}

void dashboard_parse_csq(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CSQ:");
    if (!v) {
        return;
    }
    int rssi = 99;
    int ber = 99;
    if (sscanf(v, "%d,%d", &rssi, &ber) >= 1) {
        st->csq_raw = rssi;
        if (rssi >= 0 && rssi <= 31) {
            st->rssi_dbm = -113 + 2 * rssi;
            st->signal_pct = (rssi * 100) / 31;
        } else {
            st->rssi_dbm = -113;
            st->signal_pct = 0;
        }
    }
}

void dashboard_parse_cpsi(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CPSI:");
    if (!v) {
        return;
    }
    char line[192];
    copy_trimmed_line(line, sizeof(line), v);
    if (line[0] == '\0') {
        return;
    }

    char *fields[16];
    int n = 0;
    char *p = line;
    while (p && n < 16) {
        fields[n++] = p;
        char *c = strchr(p, ',');
        if (!c) {
            break;
        }
        *c = '\0';
        p = c + 1;
    }

    if (n >= 1) {
        snprintf(st->cpsi_mode, sizeof(st->cpsi_mode), "%s", fields[0]);
    }
    if (n >= 2) {
        snprintf(st->cpsi_state, sizeof(st->cpsi_state), "%s", fields[1]);
    }
    if (n >= 7) {
        snprintf(st->cpsi_band, sizeof(st->cpsi_band), "%s", fields[6]);
    } else {
        snprintf(st->cpsi_band, sizeof(st->cpsi_band), "--");
    }
    if (n >= 12) {
        st->rsrq_db = atoi(fields[10]);
        st->rsrp_dbm = atoi(fields[11]);
    }
}

void dashboard_parse_cbc(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CBC:");
    if (!v) {
        return;
    }
    /* SIM7670G format: +CBC: 4.128V */
    if (strchr(v, '.') != NULL) {
        double volts = strtod(v, NULL);
        if (volts > 0.5 && volts < 10.0) {
            st->modem_vbat_mv = (int)llround(volts * 1000.0);
            return;
        }
    }
    /* Legacy SIMCom format: +CBC: 0,85,4128 */
    int bcs = 0, bcl = 0, mv = 0;
    if (sscanf(v, "%d,%d,%d", &bcs, &bcl, &mv) == 3 && mv > 500) {
        st->modem_vbat_mv = mv;
    }
}

void dashboard_parse_cgnssinfo(dashboard_state_t *st, const char *resp)
{
    const char *v = find_tag_value(resp, "+CGNSSINFO:");
    if (!v) {
        return;
    }
    char line[192];
    copy_trimmed_line(line, sizeof(line), v);
    if (line[0] == '\0' || line[0] == ',') {
        st->gnss_fix_mode = 0;
        st->gnss_sats_gps = 0;
        st->gnss_sats_glonass = 0;
        st->gnss_sats_bds = 0;
        st->gnss_sats_galileo = 0;
        return;
    }

    char *fields[20];
    int n = 0;
    char *p = line;
    while (p && n < 20) {
        fields[n++] = p;
        char *c = strchr(p, ',');
        if (!c) {
            break;
        }
        *c = '\0';
        p = c + 1;
    }

    if (n < 12) {
        st->gnss_fix_mode = 0;
        return;
    }

    /* Detect 4-constellation SIM7670G/SIM7672G format (N/S at [6], E/W at [8])
     * vs 3-constellation SIM7600 format (N/S at [5], E/W at [7]). */
    bool is_4const = (n >= 13) &&
                     (fields[6][0] == 'N' || fields[6][0] == 'S') &&
                     (fields[8][0] == 'E' || fields[8][0] == 'W');

    st->gnss_fix_mode = atoi(fields[0]);
    int idx_lat;
    if (is_4const) {
        st->gnss_sats_gps = atoi(fields[1]);
        st->gnss_sats_bds = atoi(fields[2]);
        st->gnss_sats_glonass = atoi(fields[3]);
        st->gnss_sats_galileo = atoi(fields[4]);
        idx_lat = 5;
    } else {
        st->gnss_sats_gps = atoi(fields[1]);
        st->gnss_sats_glonass = atoi(fields[2]);
        st->gnss_sats_bds = atoi(fields[3]);
        st->gnss_sats_galileo = 0;
        idx_lat = 4;
    }

    if (st->gnss_fix_mode >= 2 && n > idx_lat + 7 &&
        fields[idx_lat][0] != '\0' && fields[idx_lat + 2][0] != '\0') {
        st->gnss_lat = nmea_to_decimal(fields[idx_lat], fields[idx_lat + 1][0]);
        st->gnss_lon = nmea_to_decimal(fields[idx_lat + 2], fields[idx_lat + 3][0]);
        const char *d = fields[idx_lat + 4];
        const char *u = fields[idx_lat + 5];
        if (strlen(d) == 6 && strlen(u) >= 6) {
            snprintf(st->gnss_utc, sizeof(st->gnss_utc), "20%.2s-%.2s-%.2s %.2s:%.2s:%.2sZ",
                     d + 4, d + 2, d, u, u + 2, u + 4);
        }
        st->gnss_alt_m = strtod(fields[idx_lat + 6], NULL);
        st->gnss_speed_kn = strtod(fields[idx_lat + 7], NULL);
    }
}

size_t dashboard_build_status_json(const dashboard_state_t *st, char *buf, size_t buf_len)
{
    char e_board[96], e_ssid[80], e_ip[40], e_model[96], e_rev[128];
    char e_imei[48], e_iccid[64], e_sim[64], e_op[96], e_act[48];
    char e_cmode[48], e_cstate[48], e_cband[64], e_utc[64];

    json_escape_into(e_board, sizeof(e_board), st->board_id);
    json_escape_into(e_ssid, sizeof(e_ssid), st->wifi_ssid);
    json_escape_into(e_ip, sizeof(e_ip), st->wifi_ip);
    json_escape_into(e_model, sizeof(e_model), st->modem_model);
    json_escape_into(e_rev, sizeof(e_rev), st->modem_revision);
    json_escape_into(e_imei, sizeof(e_imei), st->imei);
    json_escape_into(e_iccid, sizeof(e_iccid), st->iccid);
    json_escape_into(e_sim, sizeof(e_sim), st->sim_status);
    json_escape_into(e_op, sizeof(e_op), st->operator_name);
    json_escape_into(e_act, sizeof(e_act), st->access_tech);
    json_escape_into(e_cmode, sizeof(e_cmode), st->cpsi_mode);
    json_escape_into(e_cstate, sizeof(e_cstate), st->cpsi_state);
    json_escape_into(e_cband, sizeof(e_cband), st->cpsi_band);
    json_escape_into(e_utc, sizeof(e_utc), st->gnss_utc);

    int written = snprintf(
        buf, buf_len,
        "{"
        "\"board\":\"%s\","
        "\"wifi\":{\"ssid\":\"%s\",\"ip\":\"%s\",\"esphub_connected\":%s},"
        "\"system\":{\"uptime_sec\":%lu,\"free_heap_bytes\":%lu,\"free_psram_bytes\":%lu,\"psm_high_power\":%s},"
        "\"modem\":{\"online\":%s,\"model\":\"%s\",\"revision\":\"%s\",\"imei\":\"%s\",\"iccid\":\"%s\","
        "\"sim_status\":\"%s\",\"operator\":\"%s\",\"access_tech\":\"%s\","
        "\"csq\":%d,\"rssi_dbm\":%d,\"signal_pct\":%d,"
        "\"cpsi_mode\":\"%s\",\"cpsi_state\":\"%s\",\"cpsi_band\":\"%s\",\"rsrp_dbm\":%d,\"rsrq_db\":%d},"
        "\"gnss\":{\"powered\":%s,\"ant_power\":%s,\"fix_mode\":%d,"
        "\"sats_gps\":%d,\"sats_glonass\":%d,\"sats_bds\":%d,\"sats_galileo\":%d,"
        "\"lat\":%.6f,\"lon\":%.6f,\"alt_m\":%.1f,\"speed_kn\":%.2f,\"utc\":\"%s\"},"
        "\"power\":{\"modem_vbat_mv\":%d,\"adc_bat_mv\":%d,\"adc_solar_mv\":%d}"
        "}",
        e_board,
        e_ssid, e_ip, st->esphub_connected ? "true" : "false",
        (unsigned long)st->uptime_sec, (unsigned long)st->free_heap_bytes,
        (unsigned long)st->free_psram_bytes, st->psm_high_power ? "true" : "false",
        st->modem_online ? "true" : "false", e_model, e_rev, e_imei, e_iccid,
        e_sim, e_op, e_act,
        st->csq_raw, st->rssi_dbm, st->signal_pct,
        e_cmode, e_cstate, e_cband, st->rsrp_dbm, st->rsrq_db,
        st->gnss_powered ? "true" : "false", st->gnss_ant_power ? "true" : "false",
        st->gnss_fix_mode, st->gnss_sats_gps, st->gnss_sats_glonass, st->gnss_sats_bds, st->gnss_sats_galileo,
        st->gnss_lat, st->gnss_lon, st->gnss_alt_m, st->gnss_speed_kn, e_utc,
        st->modem_vbat_mv, st->adc_bat_mv, st->adc_solar_mv);
    if (written < 0) {
        return 0;
    }
    return (size_t)written >= buf_len ? buf_len - 1 : (size_t)written;
}

size_t dashboard_build_at_json(const char *cmd, bool ok, const char *resp, char *buf, size_t buf_len)
{
    char e_cmd[192];
    char e_resp[1024];
    json_escape_into(e_cmd, sizeof(e_cmd), cmd ? cmd : "");
    json_escape_into(e_resp, sizeof(e_resp), resp ? resp : "");
    int written = snprintf(buf, buf_len,
                           "{\"cmd\":\"%s\",\"ok\":%s,\"response\":\"%s\"}",
                           e_cmd, ok ? "true" : "false", e_resp);
    if (written < 0) {
        return 0;
    }
    return (size_t)written >= buf_len ? buf_len - 1 : (size_t)written;
}
