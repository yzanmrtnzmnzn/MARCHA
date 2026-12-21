#pragma once
/*
 * Analizador NMEA 0183 minimo (RMC, GGA y GSV), sin dependencias de ESP-IDF:
 * se prueba en el PC con test/host.
 * Acepta cualquier talker (GP, GN, GL...). Lineas con o sin "\r\n" final.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool   valid;          // RMC con estado 'A' y GGA con calidad > 0
    double lat_deg;        // + norte / - sur
    double lon_deg;        // + este  / - oeste
    float  speed_kmh;
    float  course_deg;
    int    fix_quality;    // GGA: 0 = sin fix, 1 = GPS, 2 = DGPS...
    int    satellites;     // GGA: satelites USADOS en la posicion (0 hasta tener fix)
    int    sats_in_view;   // GSV: satelites a la vista (los que el GPS sabe que estan en el cielo)
    int    sats_with_signal;  // GSV: cuantos se reciben de verdad (SNR > 0)
    int    max_snr_db;     // GSV: mejor senal recibida (dB-Hz); ~30 o mas es buena
    float  hdop;
    float  altitude_m;
    bool   has_time;
    int    hour, minute, second;   // UTC
    bool   has_date;
    int    day, month, year;       // year con 4 cifras
} nmea_fix_t;

typedef enum {
    NMEA_RMC = 0,
    NMEA_GGA,
    NMEA_GSV,
    NMEA_IGNORED,        // Frase valida de otro tipo (GSA, GSV, VTG...)
    NMEA_ERR_CHECKSUM,
    NMEA_ERR_FORMAT,
} nmea_result_t;

/* Comprueba el "*HH" final contra el XOR de los caracteres entre '$' y '*'. */
bool nmea_checksum_ok(const char *line);

/* Analiza una linea y actualiza solo los campos que esa frase aporta. */
nmea_result_t nmea_parse(const char *line, nmea_fix_t *fix);

/* Construye "$<body>*HH\r\n" (p. ej. body = "PMTK220,1000"). Devuelve longitud o -1. */
int nmea_build_sentence(const char *body, char *out, size_t out_len);
