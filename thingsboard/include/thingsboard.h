#pragma once
/*
 * Cliente minimo de ThingsBoard por MQTT (v1/devices/me/...).
 *
 * Solo hace tres cosas: conectar con el access token, publicar telemetria y
 * publicar atributos. La OTA por MQTT es opcional (menuconfig -> ThingsBoard ->
 * TB_OTA_ENABLE) y viene desactivada por defecto.
 *
 * Todas las funciones de publicacion son seguras desde cualquier tarea y devuelven
 * ESP_ERR_INVALID_STATE si no hay conexion (el dato NO se guarda ni se reintenta).
 */
#include <stdbool.h>
#include "esp_err.h"

/* Crea y arranca el cliente MQTT. Llamar una vez, con el WiFi ya conectado. */
esp_err_t thingsboard_mqtt_init(void);

bool thingsboard_is_connected(void);

/* Publica un objeto JSON completo de telemetria, p. ej. "{\"pasos\":120,\"carga_n\":3.5}". */
esp_err_t thingsboard_publish_telemetry(const char *json);

/* Atajos para probar un sensor sin montar el JSON a mano: publican {"key":value}.
   key no debe contener comillas ni barras invertidas. */
esp_err_t thingsboard_publish_int(const char *key, int value);
esp_err_t thingsboard_publish_float(const char *key, float value);

/* Publica atributos del cliente (datos que no son series temporales: version, umbrales...). */
esp_err_t thingsboard_publish_attributes(const char *json);
