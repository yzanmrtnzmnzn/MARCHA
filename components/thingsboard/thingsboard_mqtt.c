/*
 * Cliente minimo de ThingsBoard por MQTT.
 *
 * - Conecta con el access token del dispositivo (usuario MQTT).
 * - Al conectar publica el atributo app_version (sirve para comprobar en ThingsBoard
 *   que la cadena WiFi -> TLS -> MQTT funciona antes de tener ningun sensor).
 * - Expone funciones para publicar telemetria y atributos desde cualquier tarea.
 *
 * - Recibe los RPC y los atributos compartidos y los pasa a quien se haya registrado
 *   (thingsboard_set_order_receiver y thingsboard_set_rpc_extension).
 *
 * No hay tarea propia de telemetria: cada componente de sensor publica lo suyo.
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

/* ------------------------------------------------------------------ ordenes recibidas */

#define TB_RPC_REQUEST_PREFIX   "v1/devices/me/rpc/request/"
#define TB_RPC_RESPONSE_PREFIX  "v1/devices/me/rpc/response/"
#define TB_SHARED_REQUEST_TOPIC  TB_ATTRIBUTES_TOPIC "/request/0"    // La OTA usa identificadores desde 1
#define TB_SHARED_RESPONSE_TOPIC TB_ATTRIBUTES_TOPIC "/response/0"
#define TB_RPC_ID_MAX_LEN       32

static receptor_orden_tb_t s_receiver = NULL;
static tb_rpc_extension_t s_extension = NULL;

void thingsboard_set_order_receiver(receptor_orden_tb_t receiver)
{
    s_receiver = receiver;
}

void thingsboard_set_rpc_extension(tb_rpc_extension_t extension)
{
    s_extension = extension;
}

esp_err_t thingsboard_publish_rpc_reply(const char *topic, const char *json)
{
    if (topic == NULL || json == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_client == NULL || !s_connected) {
        return ESP_ERR_INVALID_STATE;
    }
    // Se encola: publish() bloquearia la tarea del cliente MQTT
    return (esp_mqtt_client_enqueue(s_client, topic, json, 0, TB_QOS, 0, true) < 0) ? ESP_FAIL : ESP_OK;
}

static void subscribe_orders(esp_mqtt_client_handle_t client)
{
    esp_mqtt_client_subscribe(client, TB_RPC_REQUEST_PREFIX "+", TB_QOS);
    esp_mqtt_client_subscribe(client, TB_ATTRIBUTES_TOPIC, TB_QOS);
    esp_mqtt_client_subscribe(client, TB_ATTRIBUTES_TOPIC "/response/+", TB_QOS);
    esp_mqtt_client_enqueue(client, TB_SHARED_REQUEST_TOPIC,
                            "{\"sharedKeys\":\"" TB_CLAVES_COMPARTIDAS "\"}", 0, TB_QOS, 0, true);
}

static bool topic_is(const esp_mqtt_event_handle_t event, const char *topic)
{
    return event->topic != NULL && event->topic_len == (int)strlen(topic) &&
           memcmp(event->topic, topic, event->topic_len) == 0;
}

static void handle_rpc(const esp_mqtt_event_handle_t event)
{
    const int prefix_len = sizeof(TB_RPC_REQUEST_PREFIX) - 1;
    const int id_len = event->topic_len - prefix_len;
    if (id_len > TB_RPC_ID_MAX_LEN) {
        return;
    }
    char reply_topic[sizeof(TB_RPC_RESPONSE_PREFIX) + TB_RPC_ID_MAX_LEN];
    snprintf(reply_topic, sizeof(reply_topic), TB_RPC_RESPONSE_PREFIX "%.*s", id_len, event->topic + prefix_len);

    const bool complete = event->data_len == event->total_data_len;
    if (complete && s_extension != NULL && s_extension(event->data, event->data_len, reply_topic)) {
        return;
    }
    orden_tb_t orden;
    const bool ok = complete && s_receiver != NULL &&
                    tb_interpretar_rpc(event->data, event->data_len, &orden) && s_receiver(&orden);
    thingsboard_publish_rpc_reply(reply_topic, ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

/* Devuelve true si el mensaje era solo para aqui. Los cambios de atributos compartidos devuelven
   false porque la OTA tambien los necesita (fw_title, fw_version...). */
static bool handle_order_data(const esp_mqtt_event_handle_t event)
{
    const int prefix_len = sizeof(TB_RPC_REQUEST_PREFIX) - 1;
    if (event->topic != NULL && event->topic_len > prefix_len &&
        memcmp(event->topic, TB_RPC_REQUEST_PREFIX, prefix_len) == 0) {
        handle_rpc(event);
        return true;
    }
    const bool initial = topic_is(event, TB_SHARED_RESPONSE_TOPIC);
    if ((initial || topic_is(event, TB_ATTRIBUTES_TOPIC)) && event->data_len == event->total_data_len) {
        orden_tb_t orden;
        if (s_receiver != NULL && tb_interpretar_ajustes(event->data, event->data_len, initial, &orden)) {
            s_receiver(&orden);
        }
    }
    return initial;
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

    subscribe_orders(client);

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
    case MQTT_EVENT_DATA:
        if (handle_order_data(event)) {
            break;
        }
#if CONFIG_TB_OTA_ENABLE
        tb_ota_handle_data(event);
#endif
        break;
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
        .buffer.size = 2048,       // Un RPC con su texto cabe entero en un solo evento
        .task.stack_size = 6144,   // Los RPC se interpretan (cJSON) en esta tarea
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
