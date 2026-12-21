#include "gps.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "board_pins.h"

static const char *TAG = "gps";

#define GPS_RX_BUF       1024
#define GPS_LINE_MAX     100
#define GPS_TASK_STACK   3072
#define GPS_TASK_PRIO    4

/* Comandos PMTK de la guia de Adafruit Ultimate GPS */
/* Campos de PMTK314: GLL, RMC, VTG, GGA, GSA, GSV, ... -> RMC + GGA + GSV (satelites a la vista) */
#define PMTK_RMC_GGA_GSV  "PMTK314,0,1,0,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0"
#define PMTK_RATE_1HZ     "PMTK220,1000"

static SemaphoreHandle_t s_lock = NULL;
static nmea_fix_t s_fix;
static gps_stats_t s_stats;
static bool s_powered = false;
static bool s_ready = false;

static void handle_line(const char *line)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    nmea_result_t r = nmea_parse(line, &s_fix);
    switch (r) {
    case NMEA_GSV:          s_stats.sentences_other++; break;
    case NMEA_RMC:
    case NMEA_GGA:
        s_stats.sentences_ok++;
        if (s_fix.valid) {
            s_stats.last_fix_us = esp_timer_get_time();
        }
        break;
    case NMEA_IGNORED:      s_stats.sentences_other++; break;
    case NMEA_ERR_CHECKSUM: s_stats.checksum_errors++; break;
    default:                s_stats.format_errors++;   break;
    }
    xSemaphoreGive(s_lock);
    ESP_LOGD(TAG, "%s", line);
}

static void gps_task(void *arg)
{
    uint8_t chunk[64];
    char line[GPS_LINE_MAX];
    size_t len = 0;

    while (1) {
        int n = uart_read_bytes(BOARD_GPS_UART, chunk, sizeof(chunk), pdMS_TO_TICKS(200));
        if (n <= 0) {
            continue;
        }
        s_stats.last_rx_us = esp_timer_get_time();
        for (int i = 0; i < n; i++) {
            char c = (char)chunk[i];
            if (c == '$') {
                len = 0;                       // Empieza una frase nueva
            }
            if (c == '\r' || c == '\n') {
                if (len > 0) {
                    line[len] = '\0';
                    handle_line(line);
                    len = 0;
                }
            } else if (len < sizeof(line) - 1) {
                line[len++] = c;
            } else {
                len = 0;                       // Linea demasiado larga: se descarta
            }
        }
    }
}

esp_err_t gps_power(bool on)
{
    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_GPS_EN, on ? 1 : 0), TAG, "EN");
    s_powered = on;
    if (!on && s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_fix.valid = false;
        xSemaphoreGive(s_lock);
    }
    ESP_LOGI(TAG, "GPS %s", on ? "encendido" : "apagado");
    return ESP_OK;
}

bool gps_is_powered(void)
{
    return s_powered;
}

esp_err_t gps_send_command(const char *body)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    char buf[GPS_LINE_MAX];
    int n = nmea_build_sentence(body, buf, sizeof(buf));
    if (n < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return (uart_write_bytes(BOARD_GPS_UART, buf, n) == n) ? ESP_OK : ESP_FAIL;
}

esp_err_t gps_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock != NULL, ESP_ERR_NO_MEM, TAG, "mutex");

    gpio_config_t en = {
        .pin_bit_mask = 1ULL << BOARD_GPS_EN,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&en), TAG, "gpio EN");

    uart_config_t cfg = {
        .baud_rate = BOARD_GPS_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(BOARD_GPS_UART, GPS_RX_BUF, 0, 0, NULL, 0), TAG, "uart");
    ESP_RETURN_ON_ERROR(uart_param_config(BOARD_GPS_UART, &cfg), TAG, "uart cfg");
    ESP_RETURN_ON_ERROR(uart_set_pin(BOARD_GPS_UART, BOARD_GPS_TX, BOARD_GPS_RX,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), TAG, "uart pins");
    s_ready = true;

    ESP_RETURN_ON_ERROR(gps_power(true), TAG, "power");
    if (xTaskCreate(gps_task, "gps", GPS_TASK_STACK, NULL, GPS_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    vTaskDelay(pdMS_TO_TICKS(100));    // Deja arrancar el modulo antes de mandarle comandos
    gps_send_command(PMTK_RMC_GGA_GSV);
    gps_send_command(PMTK_RATE_1HZ);
    ESP_LOGI(TAG, "GPS en UART%d (RX=GPIO%d, TX=GPIO%d, EN=GPIO%d) a %d baudios", BOARD_GPS_UART,
             BOARD_GPS_RX, BOARD_GPS_TX, BOARD_GPS_EN, BOARD_GPS_BAUD);
    return ESP_OK;
}

bool gps_get_fix(nmea_fix_t *out)
{
    if (s_lock == NULL || out == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_fix;
    xSemaphoreGive(s_lock);
    return out->valid;
}

int gps_fix_age_s(void)
{
    if (s_stats.last_fix_us == 0) {
        return -1;
    }
    return (int)((esp_timer_get_time() - s_stats.last_fix_us) / 1000000);
}

void gps_get_stats(gps_stats_t *out)
{
    if (out == NULL || s_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_stats;
    xSemaphoreGive(s_lock);
}
