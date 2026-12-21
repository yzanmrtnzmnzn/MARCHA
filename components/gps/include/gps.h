#pragma once
/*
 * GPS Adafruit Ultimate GPS (MTK3339/PA6H) por UART2 a 9600 baudios.
 * Una tarea lee las frases NMEA y mantiene la ultima posicion.
 * El pin EN (GPIO25) apaga el modulo para ahorrar energia (se pierde el fix).
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "nmea.h"

typedef struct {
    uint32_t sentences_ok;     // RMC + GGA bien analizadas
    uint32_t sentences_other;  // Otras frases validas
    uint32_t checksum_errors;
    uint32_t format_errors;
    int64_t  last_rx_us;       // esp_timer del ultimo byte (0 = nunca)
    int64_t  last_fix_us;      // esp_timer del ultimo fix valido (0 = nunca)
} gps_stats_t;

/* Configura la UART, enciende el GPS (EN alto), pide solo RMC+GGA a 1 Hz y arranca la tarea. */
esp_err_t gps_init(void);

esp_err_t gps_power(bool on);
bool      gps_is_powered(void);

/* Copia la ultima posicion. Devuelve true si es valida. */
bool gps_get_fix(nmea_fix_t *out);

/* Segundos desde el ultimo fix valido (-1 si nunca). */
int gps_fix_age_s(void);

void gps_get_stats(gps_stats_t *out);

/* Envia un comando PMTK (body sin '$' ni checksum, p. ej. "PMTK220,1000"). */
esp_err_t gps_send_command(const char *body);
