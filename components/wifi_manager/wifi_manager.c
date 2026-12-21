#include "wifi_manager.h"
#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "bootloader_random.h"
#include "config_store.h"
#include "app_events.h"

static const char *TAG = "wifi_manager";

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

#define RECONNECT_FIRST_MS 1000     // Espera antes de cada reintento durante la conexion inicial
#define RECONNECT_MAX_MS   30000    // Tope de la espera creciente una vez en marcha

#define AP_PASS_GEN_LEN    10       // Longitud de la clave del AP generada automaticamente

static EventGroupHandle_t s_wifi_event_group = NULL;
static esp_timer_handle_t s_reconnect_timer = NULL;
static int s_retry_num = 0;
static volatile bool s_sta_enabled = false;   // true mientras queremos estar conectados como cliente
static volatile bool s_sta_online = false;    // true desde la primera IP: a partir de ahi se reintenta siempre
static bool s_has_ip = false;

static char s_ap_ssid[33];
static char s_ap_pass[CFG_VALUE_MAX_LEN];

static void reconnect_timer_cb(void *arg)
{
    if (s_sta_enabled) {
        esp_wifi_connect();
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        // En modo portal (APSTA) tambien llega este evento: ahi NO hay que conectar
        if (s_sta_enabled) {
            s_retry_num = 0;
            esp_wifi_connect();
        }
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        if (s_has_ip) {
            s_has_ip = false;
            app_events_post(APP_EVT_WIFI_DISCONNECTED, NULL, 0);
        }
        if (!s_sta_enabled) {
            return;
        }
        // Los reintentos se programan con un temporizador: un vTaskDelay aqui bloquearia
        // el bucle de eventos del sistema (WiFi, IP, MQTT...) durante la espera.
        if (s_sta_online) {
            // Ya estuvimos conectados: se reintenta siempre, cada vez mas espaciado
            uint32_t delay_ms = RECONNECT_FIRST_MS << (s_retry_num < 5 ? s_retry_num : 5);
            if (delay_ms > RECONNECT_MAX_MS) {
                delay_ms = RECONNECT_MAX_MS;
            }
            if (s_retry_num < 5) {
                s_retry_num++;
            }
            ESP_LOGW(TAG, "WiFi desconectado. Reintento en %u ms", (unsigned)delay_ms);
            esp_timer_start_once(s_reconnect_timer, (uint64_t)delay_ms * 1000);
        } else if (s_retry_num < CONFIG_STA_MAX_RETRY) {
            s_retry_num++;
            ESP_LOGI(TAG, "Reintentando conexion (%d/%d)...", s_retry_num, CONFIG_STA_MAX_RETRY);
            esp_timer_start_once(s_reconnect_timer, (uint64_t)RECONNECT_FIRST_MS * 1000);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *) event_data;
        ESP_LOGI(TAG, "IP obtenida: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        s_sta_online = true;
        s_has_ip = true;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        app_events_post(APP_EVT_WIFI_CONNECTED, NULL, 0);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *) event_data;
        ESP_LOGI(TAG, "Cliente conectado al AP, MAC:" MACSTR, MAC2STR(event->mac));
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *) event_data;
        ESP_LOGI(TAG, "Cliente desconectado del AP, MAC:" MACSTR, MAC2STR(event->mac));
    }
}

esp_err_t wifi_manager_init(void)
{
    // El grupo de eventos se crea una sola vez y no se borra nunca: el handler lo usa
    // desde otra tarea y borrarlo tras conectar dejaba una ventana de uso tras liberar.
    s_wifi_event_group = xEventGroupCreate();
    if (s_wifi_event_group == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const esp_timer_create_args_t timer_args = {
        .callback = reconnect_timer_cb,
        .name = "wifi_reconnect",
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_reconnect_timer));

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    // Las credenciales las guarda config_store: se evita que el driver las duplique en su NVS
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));
    return ESP_OK;
}

static bool wifi_connect_sta(const char *ssid, const char *password, uint32_t timeout_ms)
{
    if (ssid == NULL || strlen(ssid) == 0) {
        ESP_LOGW(TAG, "SSID vacio, no se puede conectar");
        return false;
    }

    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    s_retry_num = 0;
    s_sta_online = false;
    s_sta_enabled = true;

    wifi_config_t wifi_config = { 0 };
    strlcpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid));
    strlcpy((char *)wifi_config.sta.password, password ? password : "", sizeof(wifi_config.sta.password));
    wifi_config.sta.threshold.authmode =
        (password == NULL || strlen(password) == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;

    // Sin ESP_ERROR_CHECK: unas credenciales guardadas no validas (p. ej. una clave de menos
    // de 8 caracteres) no deben reiniciar el equipo en bucle, sino llevar al portal.
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    }
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo arrancar el WiFi como cliente (%s)", esp_err_to_name(err));
        s_sta_enabled = false;
        esp_wifi_stop();
        return false;
    }
    ESP_LOGI(TAG, "Conectando a SSID '%s'...", ssid);

    TickType_t ticks_to_wait = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                           pdFALSE, pdFALSE, ticks_to_wait);
    bool connected = (bits & WIFI_CONNECTED_BIT) != 0;

    if (!connected) {
        ESP_LOGW(TAG, "No se pudo conectar a '%s'", ssid);
        // Primero se desactiva el modo cliente para que el handler no vuelva a reintentar
        s_sta_enabled = false;
        s_sta_online = false;
        esp_timer_stop(s_reconnect_timer);
        esp_wifi_disconnect();
        esp_wifi_stop();
    } else {
        ESP_LOGI(TAG, "Conectado correctamente a '%s'", ssid);
    }
    return connected;
}

bool wifi_manager_connect_saved(void)
{
    char ssid[CFG_SSID_MAX_LEN] = { 0 };
    char pass[CFG_PASS_MAX_LEN] = { 0 };

    if (config_store_load(ssid, sizeof(ssid), pass, sizeof(pass)) != ESP_OK) {
        ESP_LOGW(TAG, "No hay credenciales guardadas validas");
        return false;
    }
    ESP_LOGI(TAG, "Credenciales leidas de la configuracion guardada: SSID='%s'", ssid);
    return wifi_connect_sta(ssid, pass, CONFIG_CONNECT_TIMEOUT_MS);
}

static void wifi_get_ap_ssid(char *out, size_t out_len)
{
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_AP, mac);
    snprintf(out, out_len, "MARCHA-%02X%02X", mac[4], mac[5]);
}

// Devuelve true si la clave se ha generado automaticamente (y por tanto hay que mostrarla)
static bool wifi_get_ap_password(char *out, size_t out_len)
{
    // 1) Clave fijada en menuconfig (queda en el sdkconfig local, que no se versiona)
    if (strlen(CONFIG_AP_PASSWORD) >= 8) {
        strlcpy(out, CONFIG_AP_PASSWORD, out_len);
        return false;
    }
    // 2) Clave propia de este dispositivo, generada en el primer arranque y guardada en NVS
    if (config_store_get_str(CFG_KEY_AP_PASS, out, out_len) == ESP_OK && strlen(out) >= 8) {
        return true;
    }
    // Sin caracteres que se confundan al leerlos (0/O, 1/l/I)
    static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
    uint8_t rnd[AP_PASS_GEN_LEN];
    // Con la radio apagada esp_fill_random solo es pseudoaleatoria:
    // se activa la fuente de entropia mientras se genera la clave.
    bootloader_random_enable();
    esp_fill_random(rnd, sizeof(rnd));
    bootloader_random_disable();
    for (int i = 0; i < AP_PASS_GEN_LEN; i++) {
        out[i] = alphabet[rnd[i] % (sizeof(alphabet) - 1)];
    }
    out[AP_PASS_GEN_LEN] = '\0';
    if (config_store_set_str(CFG_KEY_AP_PASS, out) != ESP_OK) {
        ESP_LOGW(TAG, "La clave del AP no se pudo guardar: cambiara en el proximo arranque");
    }
    return true;
}

esp_err_t wifi_manager_start_ap(void)
{
    // En modo portal la interfaz cliente solo se usa para escanear redes: sin reconexiones
    s_sta_enabled = false;
    esp_timer_stop(s_reconnect_timer);

    wifi_get_ap_ssid(s_ap_ssid, sizeof(s_ap_ssid));
    bool generated = wifi_get_ap_password(s_ap_pass, sizeof(s_ap_pass));

    wifi_config_t wifi_config = { 0 };
    strlcpy((char *)wifi_config.ap.ssid, s_ap_ssid, sizeof(wifi_config.ap.ssid));
    wifi_config.ap.ssid_len = strlen(s_ap_ssid);
    strlcpy((char *)wifi_config.ap.password, s_ap_pass, sizeof(wifi_config.ap.password));
    wifi_config.ap.max_connection = CONFIG_AP_MAX_STA_CONN;
    wifi_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_config.ap.channel = CONFIG_AP_CHANNEL;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "Modo Access Point iniciado. SSID: '%s'", s_ap_ssid);
    if (generated) {
        // Solo se muestra la clave autogenerada (propia de este dispositivo): sin ella no se
        // podria entrar al portal. La fijada en menuconfig no se escribe en el log.
        ESP_LOGI(TAG, "Clave del AP (generada para este dispositivo): %s", s_ap_pass);
    }
    return ESP_OK;
}

const char *wifi_manager_get_ap_ssid(void)
{
    return s_ap_ssid;
}

const char *wifi_manager_get_ap_password(void)
{
    return s_ap_pass;
}

int wifi_manager_ap_num_clients(void)
{
    wifi_sta_list_t list = { 0 };
    if (esp_wifi_ap_get_sta_list(&list) != ESP_OK) {
        return 0;
    }
    return list.num;
}
