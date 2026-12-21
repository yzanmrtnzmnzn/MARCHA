#pragma once
/* Cabecera PRIVADA del componente thingsboard (no esta en include/). */
#include <stdbool.h>
#include "esp_err.h"
#include "mqtt_client.h"

#define TB_TELEMETRY_TOPIC  "v1/devices/me/telemetry"
#define TB_ATTRIBUTES_TOPIC "v1/devices/me/attributes"

/* OTA de firmware por MQTT (API de firmware de ThingsBoard), en thingsboard_ota.c.
   Solo se compila con CONFIG_TB_OTA_ENABLE. */

/* Crea la tarea y las colas de la OTA. Llamar una vez, tras crear el cliente MQTT. */
esp_err_t tb_ota_init(esp_mqtt_client_handle_t client);

/* Al conectar: suscripciones de la OTA, informe del firmware instalado y peticion de los
   atributos fw_* (por si ya hay un firmware asignado). just_updated = el firmware en
   ejecucion acaba de instalarse por OTA y se acaba de confirmar. */
void tb_ota_on_connected(bool just_updated);

/* Procesa un MQTT_EVENT_DATA si es de la OTA (atributos fw_* o trozos de firmware).
   Devuelve true si lo ha consumido. */
bool tb_ota_handle_data(esp_mqtt_event_handle_t event);

/* Antes se lanzaba con el RPC startOta (RPC quitado para simplificar; queda para reusarlo): vuelve a preguntar a ThingsBoard por el firmware asignado (y permite
   reintentar uno que fallo). Devuelve false si ya hay una OTA en curso. */
bool tb_ota_check_now(void);
