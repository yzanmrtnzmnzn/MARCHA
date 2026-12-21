#pragma once
/*
 * Cola de mensajes pendientes de enviar a ThingsBoard (JSON de telemetria).
 *
 * Vive en la memoria RTC (RTC_NOINIT_ATTR): sobrevive al deep sleep y a los reinicios por
 * software (esp_restart, p. ej. el del portal), pero NO a quitar la alimentacion.
 * Asi, los datos tomados sin WiFi no se pierden al dormirse la muleta.
 *
 * - Los mensajes urgentes (SOS) van delante de todos los demas.
 * - Con la cola llena se descarta el mensaje normal mas antiguo; los urgentes no se descartan
 *   mientras haya alguno normal.
 * - Para enviar: marcha_outbox_peek() -> publicar -> marcha_outbox_remove(id). El id evita borrar otro
 *   mensaje si entre medias ha entrado uno urgente.
 * Todas las funciones son seguras entre tareas.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define MARCHA_OUTBOX_SLOTS    8
#define MARCHA_OUTBOX_MSG_MAX  480     // Incluye el '\0'

/* Crea el mutex y recupera los mensajes que quedaron del arranque anterior (si son validos). */
esp_err_t marcha_outbox_init(void);

/* Copia el mensaje en la cola. ESP_ERR_INVALID_SIZE si no cabe en MARCHA_OUTBOX_MSG_MAX. */
esp_err_t marcha_outbox_push(const char *json, bool urgent);

/* Copia el primer mensaje (sin quitarlo). Devuelve false si la cola esta vacia. */
bool marcha_outbox_peek(char *out, size_t out_len, uint32_t *id, bool *urgent);

/* Quita el mensaje con ese id (si sigue en la cola). */
void marcha_outbox_remove(uint32_t id);

int marcha_outbox_count(void);

/* Mensajes descartados por cola llena desde el ultimo encendido. */
uint32_t marcha_outbox_dropped(void);
