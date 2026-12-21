/*
 * Cliente minimo de ThingsBoard por MQTT.
 *
 * - Conecta con el access token del dispositivo (usuario MQTT).
 * - Al conectar publica el atributo app_version (sirve para comprobar en ThingsBoard
 *   que la cadena WiFi -> TLS -> MQTT funciona antes de tener ningun sensor).
 * - Expone funciones para publicar telemetria y atributos desde cualquier tarea.
 *
 * No hay RPC ni tarea propia de telemetria: cada componente de sensor publica lo suyo.
 * La OTA por MQTT (thingsboard_ota.c) solo se compila con CONFIG_TB_OTA_ENABLE.
 */
#include "thingsboard.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "mqtt_client.h"
#include "app_events.h"
#include "tb_internal.h"

#if CONFIG_TB_OTA_ENABLE
#include "ota_update.h"
#endif

static const char *TAG = "tb_mqtt";

#define TB_QOS              1
#define TB_KV_JSON_MAX_LEN  64   // {"clave":valor} de los atajos publish_int / publish_float

_Static_assert(sizeof(CONFIG_TB_ACCESS_TOKEN) > 1,
               "Falta el access token: idf.py menuconfig -> ThingsBoard -> TB_ACCESS_TOKEN");

static esp_mqtt_client_handle_t s_client = NULL;
static volatile bool s_connected = false;

/* ------------------------------------------------------------------ publicacion */

/* Publicacion bloqueante (espera a escribir en el socket). NO llamar desde el handler MQTT. */
static esp_err_t publish(const char *topic, const char *json)
{
    if (json == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_client == NULL || !s_connected) {
        return ESP_ERR_INVALID_STATE;
    }
    int msg_id = esp_mqtt_client_publish(s_client, topic, json, 0, TB_QOS, 0);
    if (msg_id < 0) {
        ESP_LOGW(TAG, "No se pudo publicar en %s", topic);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "%s <- %s", topic, json);
    return ESP_OK;
}

bool thingsboard_is_connected(void)
{
    return s_connected;
}

esp_err_t thingsboard_publish_telemetry(const char *json)
{
    return publish(TB_TELEMETRY_TOPIC, json);
}

esp_err_t thingsboard_publish_attributes(const char *json)
{
    return publish(TB_ATTRIBUTES_TOPIC, json);
}

esp_err_t thingsboard_publish_int(const char *key, int value)
{
    if (key == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    char json[TB_KV_JSON_MAX_LEN];
    int n = snprintf(json, sizeof(json), "{\"%s\":%d}", key, value);
    if (n < 0 || n >= (int)sizeof(json)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return thingsboard_publish_telemetry(json);
}

esp_err_t thingsboard_publish_float(const char *key, float value)
{
    if (key == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    char json[TB_KV_JSON_MAX_LEN];
    int n = snprintf(json, sizeof(json), "{\"%s\":%.3f}", key, (double)value);
    if (n < 0 || n >= (int)sizeof(json)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return thingsboard_publish_telemetry(json);
}

/* ------------------------------------------------------------------ eventos MQTT */

static void on_connected(esp_mqtt_client_handle_t client)
{
    s_connected = true;

#if CONFIG_TB_OTA_ENABLE
    // WiFi, TLS y broker funcionan: el firmware recien instalado por OTA se da por bueno.
    bool just_updated = ota_mark_app_valid();
#endif

    // Version instalada como atributo (ThingsBoard -> dispositivo -> Atributos de cliente).
    // Desde el handler se encola: publish() bloquearia la tarea del cliente MQTT.
    char attrs[64];
    snprintf(attrs, sizeof(attrs), "{\"app_version\":\"%s\"}", esp_app_get_description()->version);
    esp_mqtt_client_enqueue(client, TB_ATTRIBUTES_TOPIC, attrs, 0, TB_QOS, 0, true);

#if CONFIG_TB_OTA_ENABLE
    tb_ota_on_connected(just_updated);
#endif

    app_events_post(APP_EVT_MQTT_CONNECTED, NULL, 0);
}

static void on_error(const esp_mqtt_event_handle_t event)
{
    switch (event->error_handle->error_type) {
    case MQTT_ERROR_TYPE_TCP_TRANSPORT:
        ESP_LOGW(TAG, "Error de transporte, errno %d (%s)",
                 event->error_handle->esp_transport_sock_errno,
                 strerror(event->error_handle->esp_transport_sock_errno));
        break;
    case MQTT_ERROR_TYPE_CONNECTION_REFUSED:
        ESP_LOGE(TAG, "Conexion rechazada (0x%x): revisa el access token",
                 event->error_handle->connect_return_code);
        break;
    default:
        ESP_LOGW(TAG, "Error MQTT de tipo 0x%x", event->error_handle->error_type);
        break;
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Conectado a ThingsBoard");
        on_connected(event->client);
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "Desconectado de ThingsBoard (el cliente reintenta solo)");
        s_connected = false;
        app_events_post(APP_EVT_MQTT_DISCONNECTED, NULL, 0);
        break;
    case MQTT_EVENT_ERROR:
        on_error(event);
        break;
#if CONFIG_TB_OTA_ENABLE
    case MQTT_EVENT_DATA:
        // Sin OTA no hay suscripciones, asi que no llega ningun dato
        tb_ota_handle_data(event);
        break;
#endif
    default:
        break;
    }
}

/* ------------------------------------------------------------------ init */

esp_err_t thingsboard_mqtt_init(void)
{
    if (s_client != NULL) {
        return ESP_OK;
    }
    if (strncmp(CONFIG_TB_MQTT_URI, "mqtts://", 8) != 0) {
        ESP_LOGW(TAG, "MQTT SIN cifrar (%s): el token viaja en claro", CONFIG_TB_MQTT_URI);
    }

    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = CONFIG_TB_MQTT_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = CONFIG_TB_ACCESS_TOKEN,
    };

    s_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_client == NULL) {
        return ESP_FAIL;
    }

    esp_err_t err = esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);

#if CONFIG_TB_OTA_ENABLE
    // Antes de arrancar el cliente: las colas de la OTA tienen que existir cuando lleguen eventos
    if (err == ESP_OK) {
        err = tb_ota_init(s_client);
    }
#endif

    if (err == ESP_OK) {
        err = esp_mqtt_client_start(s_client);
    }
    if (err != ESP_OK) {
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        return err;
    }

    ESP_LOGI(TAG, "Cliente MQTT iniciado (%s)", CONFIG_TB_MQTT_URI);
    return ESP_OK;
}
