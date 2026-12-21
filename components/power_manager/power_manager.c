#include "power_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "board_pins.h"

static const char *TAG = "power";

static power_boot_t s_boot = POWER_BOOT_OTHER;
static RTC_DATA_ATTR unsigned s_wake_count = 0;   // Se pone a 0 al encender

static power_boot_t detect_boot_cause(void)
{
    switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT0:
        return POWER_BOOT_WAKE_SOS;
    case ESP_SLEEP_WAKEUP_EXT1:
        return POWER_BOOT_WAKE_MOTION;
    case ESP_SLEEP_WAKEUP_UNDEFINED:
        break;
    default:
        return POWER_BOOT_WAKE_OTHER;
    }
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
    case ESP_RST_EXT:
        return POWER_BOOT_POWER_ON;
    case ESP_RST_SW:
        return POWER_BOOT_RESTART;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return POWER_BOOT_PANIC;
    case ESP_RST_BROWNOUT:
        return POWER_BOOT_BROWNOUT;
    default:
        return POWER_BOOT_OTHER;
    }
}

esp_err_t power_manager_init(void)
{
    s_boot = detect_boot_cause();
    if (s_boot == POWER_BOOT_POWER_ON) {
        s_wake_count = 0;
    } else if (s_boot == POWER_BOOT_WAKE_SOS || s_boot == POWER_BOOT_WAKE_MOTION ||
               s_boot == POWER_BOOT_WAKE_OTHER) {
        s_wake_count++;
    }

    /* Tras despertar, los pines usados para despertar siguen en modo RTC: se devuelven al
       modo digital para que gpio_config() del boton SOS y la lectura de INT1 funcionen. */
    rtc_gpio_deinit(BOARD_BTN_SOS);
    rtc_gpio_deinit(BOARD_IMU_INT1);
    /* El EN del GPS se retuvo a nivel bajo para dormir: se libera para que gps_init lo maneje */
    gpio_hold_dis(BOARD_GPS_EN);

    ESP_LOGI(TAG, "Causa del arranque: %s (despertares desde el encendido: %u)",
             power_manager_boot_cause_str(), s_wake_count);
    return ESP_OK;
}

power_boot_t power_manager_boot_cause(void)
{
    return s_boot;
}

const char *power_manager_boot_cause_str(void)
{
    switch (s_boot) {
    case POWER_BOOT_POWER_ON:    return "encendido";
    case POWER_BOOT_RESTART:     return "reinicio";
    case POWER_BOOT_WAKE_SOS:    return "boton_sos";
    case POWER_BOOT_WAKE_MOTION: return "movimiento";
    case POWER_BOOT_WAKE_OTHER:  return "despertar";
    case POWER_BOOT_PANIC:       return "error";
    case POWER_BOOT_BROWNOUT:    return "caida_tension";
    default:                     return "otro";
    }
}

unsigned power_manager_wake_count(void)
{
    return s_wake_count;
}

static uint32_t s_timer_wake_s = 0;

void power_manager_set_timer_wakeup(uint32_t seconds)
{
    s_timer_wake_s = seconds;
}

void power_manager_deep_sleep(bool imu_wake)
{
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);

    /* SOS: pulsador a GND con 10k a 3V3; se anade la pull-up RTC por si acaso */
    ESP_ERROR_CHECK(esp_sleep_enable_ext0_wakeup(BOARD_BTN_SOS, 0));
    rtc_gpio_pullup_en(BOARD_BTN_SOS);
    rtc_gpio_pulldown_dis(BOARD_BTN_SOS);

    /* IMU: INT1 activa a nivel alto (GPIO34 no tiene resistencias internas) */
    if (imu_wake) {
        ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup(1ULL << BOARD_IMU_INT1, ESP_EXT1_WAKEUP_ANY_HIGH));
    }

    /* Temporizador: despierta un poco antes de la proxima alarma */
    if (s_timer_wake_s > 0) {
        ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup((uint64_t)s_timer_wake_s * 1000000ULL));
        ESP_LOGI(TAG, "Tambien despierta dentro de %lu s por una alarma", (unsigned long)s_timer_wake_s);
    }

    /* GPS apagado durante el sueno: EN a nivel bajo y retenido (GPIO25 es un pin RTC) */
    gpio_set_direction(BOARD_GPS_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_GPS_EN, 0);
    gpio_hold_en(BOARD_GPS_EN);

    /* La documentacion de ESP-IDF pide parar el WiFi antes del deep sleep */
    esp_wifi_stop();

    ESP_LOGI(TAG, "Deep sleep. Despierta con SOS%s", imu_wake ? " o con movimiento" : "");
    vTaskDelay(pdMS_TO_TICKS(50));   // Deja salir el log por la UART
    esp_deep_sleep_start();
}
