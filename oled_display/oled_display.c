#include "oled_display.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "ssd1306.h"
#include "app_events.h"
#include "i2c_bus.h"

static const char *TAG = "oled_display";

/* Pines, puerto I2C y tamano del panel: menuconfig -> "SSD1306 Configuration" */
#define PIN_SDA   CONFIG_SDA_GPIO
#define PIN_SCL   CONFIG_SCL_GPIO
#define PIN_RESET CONFIG_RESET_GPIO

#if CONFIG_SSD1306_128x32
#define OLED_HEIGHT 32
#else
#define OLED_HEIGHT 64
#endif

#define OLED_COLS 16    // Caracteres por linea con la fuente 8x8

/* Orientacion del panel: 1 = girado 180 grados (como esta montado en la muleta), 0 = normal */
#define OLED_FLIP 1

static SSD1306_t s_oled;
static bool s_present = false;
static SemaphoreHandle_t s_lock = NULL;   // El driver no es seguro entre tareas

void oled_display_show_line(int line, const char *text)
{
    if (!s_present || text == NULL) {
        return;
    }
    // Se rellena con espacios hasta el ancho de la linea para borrar el texto anterior
    char buf[OLED_COLS + 1];
    snprintf(buf, sizeof(buf), "%-*s", OLED_COLS, text);

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) != pdTRUE) {
        return;
    }
    ssd1306_display_text(&s_oled, line, buf, strlen(buf), false);
    xSemaphoreGive(s_lock);
}

void oled_display_power(bool on)
{
    if (!s_present) {
        return;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) != pdTRUE) {
        return;
    }
    if (on) {
        ssd1306_display_on(&s_oled);
    } else {
        ssd1306_display_off(&s_oled);   // Antes del deep sleep: la pantalla deja de consumir
    }
    xSemaphoreGive(s_lock);
}

/* Estado de las comunicaciones. Las lineas libres quedan para el proyecto (hora, bateria...). */
static void on_status(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    switch (id) {
    case APP_EVT_WIFI_CONNECTED:    oled_display_show_line(2, "WiFi: OK"); break;
    case APP_EVT_WIFI_DISCONNECTED: oled_display_show_line(2, "WiFi: --"); break;
    case APP_EVT_MQTT_CONNECTED:    oled_display_show_line(3, "MQTT: OK"); break;
    case APP_EVT_MQTT_DISCONNECTED: oled_display_show_line(3, "MQTT: --"); break;
    default: break;
    }
}

esp_err_t oled_display_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    // La OLED comparte el bus I2C con el IMU (componente i2c_bus, creado en app_main).
    // i2c_master_init() del driver crearia un segundo bus en el mismo puerto y fallaria.
    if (i2c_bus_get() == NULL || i2c_bus_probe(I2C_ADDRESS) != ESP_OK) {
        ESP_LOGE(TAG, "La pantalla OLED no responde en 0x%02X: se continua sin ella", I2C_ADDRESS);
        return ESP_ERR_NOT_FOUND;
    }
    s_oled._i2c_bus_handle = i2c_bus_get();
    i2c_device_add(&s_oled, I2C_NUM_0, PIN_RESET, I2C_ADDRESS);
    // i2c_device_add() deja _flip a false: el giro se fija despues y antes de ssd1306_init()
    s_oled._flip = OLED_FLIP;
    if (ssd1306_init(&s_oled, 128, OLED_HEIGHT) != ESP_OK) {
        ESP_LOGE(TAG, "La pantalla OLED no responde: se continua sin ella");
        return ESP_ERR_NOT_FOUND;
    }
    s_present = true;

    ssd1306_clear_screen(&s_oled, false);
    ssd1306_contrast(&s_oled, 0xff);

    // show_line recorta a 16 caracteres: "MARCHA" y la version van en lineas separadas
    char version[48];
    snprintf(version, sizeof(version), "v%s", esp_app_get_description()->version);
    oled_display_show_line(0, "MARCHA");
    oled_display_show_line(1, version);
    oled_display_show_line(2, "WiFi: --");
    oled_display_show_line(3, "MQTT: --");

    esp_err_t err = ESP_OK;
    const app_event_id_t ids[] = {
        APP_EVT_WIFI_CONNECTED, APP_EVT_WIFI_DISCONNECTED,
        APP_EVT_MQTT_CONNECTED, APP_EVT_MQTT_DISCONNECTED,
    };
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]) && err == ESP_OK; i++) {
        err = app_events_subscribe(ids[i], on_status, NULL);
    }
    return err;
}
