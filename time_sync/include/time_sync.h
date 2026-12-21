#pragma once
/*
 * Hora del sistema por SNTP (para la OLED y para fechar la telemetria).
 * La hora del ESP32 sigue contando durante el deep sleep: tras despertar es valida
 * aunque todavia no haya WiFi. Se pierde al quitar la alimentacion.
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Configura la zona horaria (menuconfig -> MARCHA - Hora). Llamar al arrancar. */
esp_err_t time_sync_init(void);

/* Arranca el cliente SNTP. Llamar una vez con el WiFi conectado (resincroniza solo). */
esp_err_t time_sync_start(void);

/* true si la hora del sistema es real (sincronizada en este arranque o antes de dormir). */
bool time_sync_is_valid(void);

/* Milisegundos desde 1970 (UTC), o -1 si la hora no es valida. */
int64_t time_sync_now_ms(void);
