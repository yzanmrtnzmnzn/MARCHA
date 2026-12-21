#include <stdbool.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "config_store.h"
#include "wifi_manager.h"
#include "web_portal.h"

#include "app_events.h"
#include "oled_display.h"
#include "thingsboard.h"

#include "i2c_bus.h"
#include "power_manager.h"
#include "sensor_hub.h"
#include "time_sync.h"

static const char *TAG = "marcha";

static bool has_wifi_config(void)
{
    char ssid[CFG_SSID_MAX_LEN];
    char pass[CFG_PASS_MAX_LEN];

    return config_store_load(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK;
}

/* Veto del deep sleep en modo portal: no dormir con un movil conectado configurando la muleta */
static bool portal_in_use(void)
{
    return wifi_manager_ap_num_clients() > 0;
}

static void start_station_mode(void)
{
    // Los sensores y actuadores ya estan en marcha (sensor_hub_start, antes del WiFi).
    // Aqui solo se arranca lo que necesita red: ThingsBoard y la hora por SNTP.
    ESP_ERROR_CHECK(thingsboard_mqtt_init());
    ESP_ERROR_CHECK(time_sync_start());
    sensor_hub_set_auto_sleep(true, NULL);
}


static void start_portal_mode(bool retry_later)
{
    // La OLED deja las lineas 2-5 al portal. Si ya habia una red guardada (solo no estaba
    // disponible) la muleta puede dormirse mientras nadie use el portal.
    sensor_hub_set_portal_mode(true);
    if (retry_later) {
        sensor_hub_set_auto_sleep(true, portal_in_use);
    }

    ESP_ERROR_CHECK(wifi_manager_start_ap());
    ESP_ERROR_CHECK(web_portal_start());

    oled_display_show_line(2, "Modo config. AP:");
    oled_display_show_line(3, wifi_manager_get_ap_ssid());
    oled_display_show_line(4, wifi_manager_get_ap_password());
    oled_display_show_line(5, "192.168.4.1");

    if (!retry_later || CONFIG_PORTAL_TIMEOUT_S <= 0) {
        return;
    }
    int idle_s = 0;
    while (idle_s < CONFIG_PORTAL_TIMEOUT_S) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        idle_s = (wifi_manager_ap_num_clients() > 0) ? 0 : idle_s + 1;
    }
    ESP_LOGW(TAG, "Portal sin uso. Reiniciando para reintentar la conexion WiFi");
    esp_restart();
}

void app_main(void)
{
    ESP_ERROR_CHECK(config_store_init());
    ESP_ERROR_CHECK(app_events_init());
    ESP_ERROR_CHECK(power_manager_init());   // Causa del arranque; libera los pines del deep sleep
    ESP_ERROR_CHECK(time_sync_init());       // Zona horaria (la hora sigue valida tras el deep sleep)
    ESP_ERROR_CHECK(i2c_bus_init());         // Bus I2C compartido por la OLED y el IMU

    esp_err_t err = oled_display_init();
    if (err == ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "Sin pantalla OLED: se continua sin ella");
    } else {
        ESP_ERROR_CHECK(err);
    }

    // Sensores, botones y actuadores ANTES del WiFi: conectar tarda hasta
    // CONFIG_CONNECT_TIMEOUT_MS y un SOS en ese tiempo no se debe perder.
    ESP_ERROR_CHECK(sensor_hub_start());

    ESP_ERROR_CHECK(wifi_manager_init());

    bool configured = has_wifi_config();

    if (configured && wifi_manager_connect_saved()) {
        ESP_LOGI(TAG, "WiFi conectado. Arrancando monitorizacion (modo cliente)");
        start_station_mode();
    } else {
        ESP_LOGW(TAG, "Sin conexion WiFi o sin configurar. Arrancando Access Point + portal de configuracion");
        start_portal_mode(configured);
    }
}
