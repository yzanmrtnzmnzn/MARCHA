#include "nmea.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NMEA_MAX_FIELDS 20
#define NMEA_MAX_LEN    100   // 82 segun la norma; margen para receptores que se pasan

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool nmea_checksum_ok(const char *line)
{
    if (line == NULL || line[0] != '$') {
        return false;
    }
    uint8_t cs = 0;
    const char *p = line + 1;
    while (*p && *p != '*') {
        cs ^= (uint8_t)*p++;
    }
    if (*p != '*') {
        return false;
    }
    int hi = hex_val(p[1]);
    int lo = (hi >= 0) ? hex_val(p[2]) : -1;
    return lo >= 0 && cs == (uint8_t)((hi << 4) | lo);
}

/* Parte la frase (sin '$' ni checksum) por comas conservando campos vacios. */
static int split_fields(char *buf, char **fields, int max)
{
    int n = 0;
    char *p = buf;
    fields[n++] = p;
    while (*p && n < max) {
        if (*p == ',') {
            *p = '\0';
            fields[n++] = p + 1;
        }
        p++;
    }
    return n;
}

/* "ddmm.mmmm" o "dddmm.mmmm" + hemisferio -> grados decimales */
static bool parse_coord(const char *val, const char *hemi, double *out)
{
    if (val[0] == '\0' || hemi[0] == '\0') {
        return false;
    }
    double raw = atof(val);
    int deg = (int)(raw / 100.0);
    double minutes = raw - deg * 100.0;
    double d = deg + minutes / 60.0;
    if (hemi[0] == 'S' || hemi[0] == 'W') {
        d = -d;
    } else if (hemi[0] != 'N' && hemi[0] != 'E') {
        return false;
    }
    *out = d;
    return true;
}

static void parse_time(const char *val, nmea_fix_t *fix)
{
    if (strlen(val) >= 6) {
        fix->hour = (val[0] - '0') * 10 + (val[1] - '0');
        fix->minute = (val[2] - '0') * 10 + (val[3] - '0');
        fix->second = (val[4] - '0') * 10 + (val[5] - '0');
        fix->has_time = true;
    }
}

static nmea_result_t parse_rmc(char **f, int n, nmea_fix_t *fix)
{
    // 0:xxRMC 1:hora 2:estado 3:lat 4:N/S 5:lon 6:E/W 7:nudos 8:rumbo 9:fecha ...
    if (n < 10) {
        return NMEA_ERR_FORMAT;
    }
    parse_time(f[1], fix);
    bool active = (f[2][0] == 'A');
    double lat, lon;
    if (active && parse_coord(f[3], f[4], &lat) && parse_coord(f[5], f[6], &lon)) {
        fix->lat_deg = lat;
        fix->lon_deg = lon;
        fix->valid = true;
    } else {
        fix->valid = false;
    }
    if (f[7][0]) fix->speed_kmh = (float)(atof(f[7]) * 1.852);
    if (f[8][0]) fix->course_deg = (float)atof(f[8]);
    if (strlen(f[9]) == 6) {
        fix->day = (f[9][0] - '0') * 10 + (f[9][1] - '0');
        fix->month = (f[9][2] - '0') * 10 + (f[9][3] - '0');
        fix->year = 2000 + (f[9][4] - '0') * 10 + (f[9][5] - '0');
        fix->has_date = true;
    }
    return NMEA_RMC;
}

static nmea_result_t parse_gga(char **f, int n, nmea_fix_t *fix)
{
    // 0:xxGGA 1:hora 2:lat 3:N/S 4:lon 5:E/W 6:calidad 7:satelites 8:hdop 9:altitud 10:M ...
    if (n < 10) {
        return NMEA_ERR_FORMAT;
    }
    parse_time(f[1], fix);
    fix->fix_quality = atoi(f[6]);
    fix->satellites = atoi(f[7]);
    fix->hdop = f[8][0] ? (float)atof(f[8]) : 0.0f;
    if (f[9][0]) fix->altitude_m = (float)atof(f[9]);
    if (fix->fix_quality > 0) {
        double lat, lon;
        if (parse_coord(f[2], f[3], &lat) && parse_coord(f[4], f[5], &lon)) {
            fix->lat_deg = lat;
            fix->lon_deg = lon;
        }
    } else {
        fix->valid = false;
    }
    return NMEA_GGA;
}

/* GSV: el grupo viene repartido en varias frases (hasta 4 satelites por frase).
   Se acumula y se publica al llegar la ultima frase del grupo. */
static int s_gsv_signal = 0;
static int s_gsv_max_snr = 0;

static nmea_result_t parse_gsv(char **f, int n, nmea_fix_t *fix)
{
    // 0:xxGSV 1:total de frases 2:numero de frase 3:satelites a la vista
    // 4..7, 8..11, ...: PRN, elevacion, azimut, SNR (SNR vacio = no se recibe)
    if (n < 4) {
        return NMEA_ERR_FORMAT;
    }
    int total = atoi(f[1]);
    int num = atoi(f[2]);
    if (num == 1) {
        s_gsv_signal = 0;
        s_gsv_max_snr = 0;
    }
    for (int i = 7; i < n; i += 4) {
        if (f[i][0] != '\0') {
            int snr = atoi(f[i]);
            if (snr > 0) {
                s_gsv_signal++;
                if (snr > s_gsv_max_snr) {
                    s_gsv_max_snr = snr;
                }
            }
        }
    }
    if (num == total) {
        fix->sats_in_view = atoi(f[3]);
        fix->sats_with_signal = s_gsv_signal;
        fix->max_snr_db = s_gsv_max_snr;
    }
    return NMEA_GSV;
}

nmea_result_t nmea_parse(const char *line, nmea_fix_t *fix)
{
    if (line == NULL || fix == NULL || line[0] != '$') {
        return NMEA_ERR_FORMAT;
    }
    if (!nmea_checksum_ok(line)) {
        return NMEA_ERR_CHECKSUM;
    }
    char buf[NMEA_MAX_LEN];
    size_t len = strcspn(line + 1, "*");
    if (len >= sizeof(buf)) {
        return NMEA_ERR_FORMAT;
    }
    memcpy(buf, line + 1, len);
    buf[len] = '\0';

    char *f[NMEA_MAX_FIELDS];
    int n = split_fields(buf, f, NMEA_MAX_FIELDS);
    if (strlen(f[0]) != 5) {
        return NMEA_IGNORED;   // Frases propietarias ($PMTK...) u otras
    }
    const char *type = f[0] + 2;   // Se salta el talker (GP, GN, GL...)
    if (strcmp(type, "RMC") == 0) return parse_rmc(f, n, fix);
    if (strcmp(type, "GGA") == 0) return parse_gga(f, n, fix);
    if (strcmp(type, "GSV") == 0) return parse_gsv(f, n, fix);
    return NMEA_IGNORED;
}

int nmea_build_sentence(const char *body, char *out, size_t out_len)
{
    if (body == NULL || out == NULL) {
        return -1;
    }
    uint8_t cs = 0;
    for (const char *p = body; *p; p++) {
        cs ^= (uint8_t)*p;
    }
    int n = snprintf(out, out_len, "$%s*%02X\r\n", body, cs);
    return (n > 0 && (size_t)n < out_len) ? n : -1;
}
