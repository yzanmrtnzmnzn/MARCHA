/*
 * OTA de firmware por MQTT con la API de firmware de ThingsBoard. Sin HTTP.
 *
 * 1. Al conectar, el dispositivo pide los atributos compartidos fw_title, fw_version,
 *    fw_size, fw_checksum y fw_checksum_algorithm (v1/devices/me/attributes/request/N).
 *    Tambien los recibe cuando cambian (suscripcion a v1/devices/me/attributes), que es
 *    lo que pasa al asignar un paquete OTA al dispositivo o a su perfil.
 * 2. Si el firmware asignado es de este proyecto y de una version posterior, lo pide por
 *    trozos: publica el tamano del trozo en v2/fw/request/{peticion}/chunk/{indice} y lo
 *    recibe en v2/fw/response/{peticion}/chunk/{indice}.
 * 3. Cada trozo se graba en la particion OTA libre (componente ota_update). Al final se
 *    comprueba el SHA-256 y se reinicia con el firmware nuevo.
 * 4. El progreso se informa con la telemetria fw_state (DOWNLOADING, DOWNLOADED, VERIFIED,
 *    UPDATING, UPDATED o FAILED + fw_error) y current_fw_title / current_fw_version.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_app_desc.h"
#include "cJSON.h"
#include "thingsboard.h"
#include "ota_update.h"
#include "tb_internal.h"

static const char *TAG = "tb_ota";

#define TB_ATTR_REQUEST_TOPIC    "v1/devices/me/attributes/request/"
#define TB_ATTR_RESPONSE_TOPIC   "v1/devices/me/attributes/response/"
#define TB_FW_REQUEST_TOPIC      "v2/fw/request/"
#define TB_FW_RESPONSE_TOPIC     "v2/fw/response/"
#define TB_FW_RESPONSE_SUBSCRIBE "v2/fw/response/+/chunk/+"
#define TB_FW_SHARED_KEYS \
    "{\"sharedKeys\":\"fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm\"}"

#define OTA_TASK_STACK    6144
#define OTA_TASK_PRIO     5
#define OTA_CHUNK_RETRIES 3
#define OTA_CHUNK_SIZE    CONFIG_TB_OTA_CHUNK_SIZE

typedef struct {
    char title[33];      // mismo limite que project_name de esp_app_desc_t
    char version[33];
    char checksum[129];  // hexadecimal (SHA-256 = 64 caracteres)
    char algorithm[16];
    uint32_t size;
} fw_info_t;

static esp_mqtt_client_handle_t s_client = NULL;
static QueueHandle_t s_info_queue = NULL;    // fw_info_t: firmware asignado en ThingsBoard
static QueueHandle_t s_chunk_queue = NULL;   // int: bytes del trozo recibido completo
static uint8_t *s_chunk_buf = NULL;
static volatile bool s_busy = false;
static volatile uint32_t s_fw_request_id = 0;
static volatile int32_t s_wait_chunk = -1;   // indice del trozo esperado (-1 = ninguno)
static uint32_t s_attr_request_id = 0;       // solo se usa desde la tarea MQTT
static char s_failed_checksum[129];          // ultimo firmware que fallo: no se reintenta solo

/* Estado del mensaje que esta llegando (un trozo grande llega en varios eventos
   MQTT_EVENT_DATA y solo el primero trae el topic). Solo se usa desde la tarea MQTT. */
static bool s_rx_fw = false;
static bool s_rx_drop = false;


/* ------------------------------------------------------------------ informes */

static void publish_telemetry_async(const char *json)
{
    // enqueue no bloquea, asi que vale tanto desde el handler MQTT como desde la tarea OTA
    if (esp_mqtt_client_enqueue(s_client, TB_TELEMETRY_TOPIC, json, 0, 1, 0, true) < 0) {
        ESP_LOGW(TAG, "No se pudo encolar %s", json);
    }
}

/* error: texto fijo nuestro (nunca datos recibidos, para no romper el JSON) */
static void report_state(const char *state, const char *error)
{
    char json[192];

    if (error != NULL) {
        snprintf(json, sizeof(json), "{\"fw_state\":\"%s\",\"fw_error\":\"%s\"}", state, error);
        ESP_LOGE(TAG, "OTA fallida: %s", error);
    } else {
        snprintf(json, sizeof(json), "{\"fw_state\":\"%s\"}", state);
        ESP_LOGI(TAG, "fw_state = %s", state);
    }
    publish_telemetry_async(json);
}

static void report_current_firmware(bool updated)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char json[160];

    snprintf(json, sizeof(json),
             "{\"current_fw_title\":\"%s\",\"current_fw_version\":\"%s\"%s}",
             app->project_name, app->version, updated ? ",\"fw_state\":\"UPDATED\"" : "");
    publish_telemetry_async(json);
}


/* ------------------------------------------------- peticion de los atributos */

static bool request_firmware_info(void)
{
    char topic[sizeof(TB_ATTR_REQUEST_TOPIC) + 12];

    snprintf(topic, sizeof(topic), TB_ATTR_REQUEST_TOPIC "%" PRIu32, ++s_attr_request_id);
    return esp_mqtt_client_enqueue(s_client, topic, TB_FW_SHARED_KEYS, 0, 1, 0, true) >= 0;
}

static bool copy_json_string(const cJSON *obj, const char *key, char *out, size_t out_len)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);

    if (!cJSON_IsString(item) || item->valuestring == NULL ||
        strlen(item->valuestring) == 0 || strlen(item->valuestring) >= out_len) {
        return false;
    }
    strlcpy(out, item->valuestring, out_len);
    return true;
}

/* Respuesta a la peticion ({"shared":{...}}) o actualizacion de atributos compartidos. */
static void handle_attributes(const char *data, int len, bool is_response)
{
    cJSON *root = cJSON_ParseWithLength(data, len);

    if (root == NULL) {
        ESP_LOGW(TAG, "Atributos con JSON no valido");
        return;
    }

    const cJSON *obj = is_response ? cJSON_GetObjectItemCaseSensitive(root, "shared") : root;

    if (!is_response) {
        // Una actualizacion puede traer solo parte de los fw_*: se pide el conjunto completo
        if (cJSON_IsObject(obj) &&
            (cJSON_HasObjectItem(obj, "fw_title") || cJSON_HasObjectItem(obj, "fw_version") ||
             cJSON_HasObjectItem(obj, "fw_checksum") || cJSON_HasObjectItem(obj, "fw_size"))) {
            ESP_LOGI(TAG, "Cambio en el firmware asignado: se piden los datos");
            request_firmware_info();
        }
        cJSON_Delete(root);
        return;
    }

    fw_info_t info = { 0 };
    const cJSON *size = cJSON_IsObject(obj) ? cJSON_GetObjectItemCaseSensitive(obj, "fw_size") : NULL;

    if (cJSON_IsObject(obj) &&
        copy_json_string(obj, "fw_title", info.title, sizeof(info.title)) &&
        copy_json_string(obj, "fw_version", info.version, sizeof(info.version)) &&
        copy_json_string(obj, "fw_checksum", info.checksum, sizeof(info.checksum)) &&
        copy_json_string(obj, "fw_checksum_algorithm", info.algorithm, sizeof(info.algorithm)) &&
        cJSON_IsNumber(size) && size->valuedouble > 0 && size->valuedouble < (double)UINT32_MAX) {

        info.size = (uint32_t)size->valuedouble;
        xQueueOverwrite(s_info_queue, &info);
    } else {
        ESP_LOGI(TAG, "No hay firmware asignado en ThingsBoard");
    }

    cJSON_Delete(root);
}


/* ---------------------------------------------------- recepcion de los trozos */

static bool topic_starts_with(const esp_mqtt_event_handle_t e, const char *prefix)
{
    size_t n = strlen(prefix);
    return (size_t)e->topic_len >= n && strncmp(e->topic, prefix, n) == 0;
}

static bool topic_equals(const esp_mqtt_event_handle_t e, const char *topic)
{
    return (size_t)e->topic_len == strlen(topic) && strncmp(e->topic, topic, e->topic_len) == 0;
}

/* true si el trozo que empieza a llegar es justo el que se esta esperando */
static bool accept_chunk(const esp_mqtt_event_handle_t e)
{
    char topic[64];
    unsigned long request_id, chunk;

    if (e->topic_len >= (int)sizeof(topic) || s_chunk_buf == NULL || s_wait_chunk < 0) {
        return false;
    }
    memcpy(topic, e->topic, e->topic_len);
    topic[e->topic_len] = '\0';

    if (sscanf(topic, TB_FW_RESPONSE_TOPIC "%lu/chunk/%lu", &request_id, &chunk) != 2 ||
        request_id != s_fw_request_id || (long)chunk != (long)s_wait_chunk) {
        return false;   // respuesta atrasada o duplicada
    }
    if (e->total_data_len > OTA_CHUNK_SIZE) {
        ESP_LOGW(TAG, "Trozo de %d bytes, mayor que el pedido", e->total_data_len);
        return false;
    }
    return true;
}

bool tb_ota_handle_data(esp_mqtt_event_handle_t e)
{
    if (e->topic != NULL && e->topic_len > 0) {
        // Primer (o unico) evento de un mensaje nuevo
        s_rx_fw = false;

        if (topic_starts_with(e, TB_FW_RESPONSE_TOPIC)) {
            s_rx_fw = true;
            s_rx_drop = !accept_chunk(e);
        } else if (topic_equals(e, TB_ATTRIBUTES_TOPIC) ||
                   topic_starts_with(e, TB_ATTR_RESPONSE_TOPIC)) {
            if (e->data_len != e->total_data_len) {
                ESP_LOGW(TAG, "Atributos fragmentados, se ignoran");
            } else {
                handle_attributes(e->data, e->data_len, topic_starts_with(e, TB_ATTR_RESPONSE_TOPIC));
            }
            return true;
        } else {
            return false;
        }
    } else if (!s_rx_fw) {
        return false;   // continuacion de un mensaje que no es de la OTA
    }

    if (s_rx_drop) {
        return true;
    }

    if (e->current_data_offset < 0 || e->current_data_offset + e->data_len > OTA_CHUNK_SIZE) {
        s_rx_drop = true;
        return true;
    }
    if (e->data_len > 0) {
        memcpy(s_chunk_buf + e->current_data_offset, e->data, e->data_len);
    }

    if (e->current_data_offset + e->data_len == e->total_data_len) {
        int len = e->total_data_len;   // 0 = ThingsBoard no tiene mas datos
        s_wait_chunk = -1;
        s_rx_fw = false;
        xQueueOverwrite(s_chunk_queue, &len);
    }
    return true;
}


/* ------------------------------------------------------------- tarea de la OTA */

/* Pide un trozo y espera a que llegue entero. Devuelve los bytes recibidos o -1. */
static int fetch_chunk(uint32_t index)
{
    char topic[sizeof(TB_FW_REQUEST_TOPIC) + 32];
    char payload[12];

    snprintf(topic, sizeof(topic), TB_FW_REQUEST_TOPIC "%" PRIu32 "/chunk/%" PRIu32,
             s_fw_request_id, index);
    snprintf(payload, sizeof(payload), "%d", OTA_CHUNK_SIZE);

    for (int attempt = 1; attempt <= OTA_CHUNK_RETRIES; attempt++) {
        if (!thingsboard_is_connected()) {
            return -1;
        }

        int len = -1;
        xQueueReset(s_chunk_queue);
        s_wait_chunk = (int32_t)index;

        if (esp_mqtt_client_publish(s_client, topic, payload, 0, 1, 0) < 0) {
            ESP_LOGW(TAG, "No se pudo pedir el trozo %" PRIu32, index);
            vTaskDelay(pdMS_TO_TICKS(1000));
        } else if (xQueueReceive(s_chunk_queue, &len,
                                 pdMS_TO_TICKS(CONFIG_TB_OTA_CHUNK_TIMEOUT_S * 1000)) == pdTRUE) {
            return len;
        } else {
            ESP_LOGW(TAG, "Sin respuesta al trozo %" PRIu32 " (intento %d de %d)",
                     index, attempt, OTA_CHUNK_RETRIES);
        }
        s_wait_chunk = -1;
    }
    return -1;
}

/* retry: el fallo es de comunicacion y se puede reintentar solo al reconectar.
   Si no, ese firmware no se vuelve a intentar hasta el RPC startOta (evita bucles). */
static void ota_failed(const fw_info_t *info, const char *error, bool retry)
{
    ota_update_abort();
    if (!retry) {
        strlcpy(s_failed_checksum, info->checksum, sizeof(s_failed_checksum));
    }
    report_state("FAILED", error);
}

static void process_firmware(const fw_info_t *info)
{
    const esp_app_desc_t *app = esp_app_get_description();

    ESP_LOGI(TAG, "Firmware asignado: %s %s (%" PRIu32 " bytes, %s)",
             info->title, info->version, info->size, info->algorithm);

    if (strcmp(info->title, app->project_name) != 0) {
        report_state("FAILED", "El titulo del paquete OTA no coincide con el del proyecto");
        return;
    }
    if (strcmp(info->version, app->version) == 0) {
        ESP_LOGI(TAG, "El firmware asignado ya es el instalado");
        report_state("UPDATED", NULL);
        return;
    }
    if (!ota_update_is_newer_version(info->version, app->version)) {
        report_state("FAILED", "La version asignada no es posterior a la instalada");
        return;
    }
    if (strcasecmp(info->algorithm, "SHA256") != 0) {
        report_state("FAILED", "Algoritmo de checksum no soportado: usa SHA256");
        return;
    }
    if (strcmp(info->checksum, s_failed_checksum) == 0) {
        ESP_LOGW(TAG, "Este firmware ya fallo. Usa el RPC startOta para reintentarlo");
        return;
    }

    if (s_chunk_buf == NULL) {
        // Se reserva en la primera OTA y no se libera (la tarea MQTT puede estar escribiendo)
        s_chunk_buf = malloc(OTA_CHUNK_SIZE);
        if (s_chunk_buf == NULL) {
            report_state("FAILED", "Sin memoria para la OTA");
            return;
        }
    }

    report_state("DOWNLOADING", NULL);

    if (ota_update_begin(info->size) != ESP_OK) {
        ota_failed(info, "No se pudo preparar la particion OTA", false);
        return;
    }

    s_fw_request_id++;   // peticion nueva para cada actualizacion
    uint32_t received = 0;
    uint32_t index = 0;
    int last_percent = -1;

    while (received < info->size) {
        int len = fetch_chunk(index);

        if (len < 0) {
            ota_failed(info, "No llegan los trozos del firmware", true);
            return;
        }
        if (len == 0) {
            ota_failed(info, "El firmware recibido es mas corto que fw_size", false);
            return;
        }

        esp_err_t err = ota_update_write(s_chunk_buf, (size_t)len);

        if (err == ESP_ERR_INVALID_VERSION) {
            ota_failed(info, "La imagen no es de este proyecto o no es posterior", false);
            return;
        }
        if (err != ESP_OK) {
            ota_failed(info, "Error escribiendo el firmware en la flash", false);
            return;
        }

        received += (uint32_t)len;
        index++;

        int percent = (int)((uint64_t)received * 100U / info->size);
        if (percent / 10 != last_percent / 10) {
            ESP_LOGI(TAG, "Descargado %d%% (%" PRIu32 " de %" PRIu32 " bytes)",
                     percent, received, info->size);
            last_percent = percent;
        }
    }

    report_state("DOWNLOADED", NULL);

    if (ota_update_verify(info->checksum) != ESP_OK) {
        ota_failed(info, "El checksum SHA-256 no coincide", false);
        return;
    }
    report_state("VERIFIED", NULL);

    if (ota_update_apply() != ESP_OK) {
        ota_failed(info, "La imagen descargada no es valida", false);
        return;
    }
    report_state("UPDATING", NULL);

    // Margen para que salga el ultimo estado antes de reiniciar
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "OTA completada. Reiniciando...");
    esp_restart();
}

static void ota_task(void *arg)
{
    (void)arg;
    fw_info_t info;

    while (1) {
        if (xQueueReceive(s_info_queue, &info, portMAX_DELAY) == pdTRUE) {
            s_busy = true;
            process_firmware(&info);
            s_busy = false;
        }
    }
}


/* ---------------------------------------------------------------- interfaz */

esp_err_t tb_ota_init(esp_mqtt_client_handle_t client)
{
    s_client = client;
    s_info_queue = xQueueCreate(1, sizeof(fw_info_t));
    s_chunk_queue = xQueueCreate(1, sizeof(int));

    if (s_info_queue == NULL || s_chunk_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(ota_task, "tb_ota", OTA_TASK_STACK, NULL, OTA_TASK_PRIO, NULL) != pdPASS) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

void tb_ota_on_connected(bool just_updated)
{
    esp_mqtt_client_subscribe(s_client, TB_ATTRIBUTES_TOPIC, 1);
    esp_mqtt_client_subscribe(s_client, TB_ATTR_RESPONSE_TOPIC "+", 1);
    esp_mqtt_client_subscribe(s_client, TB_FW_RESPONSE_SUBSCRIBE, 1);

    report_current_firmware(just_updated);

    // Aunque haya una OTA en curso: si se corto por la desconexion, la respuesta queda en
    // cola y se reintenta en cuanto la tarea OTA termine con el intento fallido.
    request_firmware_info();
}

bool tb_ota_check_now(void)
{
    if (s_busy) {
        ESP_LOGW(TAG, "Ya hay una OTA en curso");
        return false;
    }
    s_failed_checksum[0] = '\0';   // permite reintentar un firmware que fallo
    return request_firmware_info();
}
