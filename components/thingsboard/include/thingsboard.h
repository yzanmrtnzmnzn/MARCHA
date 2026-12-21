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
#include "tb_control.h"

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


/* ---- Ordenes que llegan de ThingsBoard (RPC y atributos compartidos) ----
   Registrar ANTES de thingsboard_mqtt_init(). Se ejecutan en la tarea MQTT: no deben bloquear. */

/* Recibe los RPC aviso / parar_aviso y los atributos compartidos TB_CLAVES_COMPARTIDAS. */
void thingsboard_set_order_receiver(receptor_orden_tb_t receiver);

/* RPC adicionales: devuelve true si el metodo es suyo (y entonces responde en reply_topic). */
typedef bool (*tb_rpc_extension_t)(const char *json, size_t len, const char *reply_topic);
void thingsboard_set_rpc_extension(tb_rpc_extension_t extension);

/* Encola la respuesta a un RPC. Se puede llamar desde la tarea MQTT. */
esp_err_t thingsboard_publish_rpc_reply(const char *topic, const char *json);
