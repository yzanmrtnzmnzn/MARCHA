#include "buttons.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "board_pins.h"

static const char *TAG = "buttons";

#define BTN_POLL_MS      10
#define BTN_DEBOUNCE_MS  30
#define BTN_TASK_STACK   4096   // El callback del SOS monta un JSON
#define BTN_TASK_PRIO    6

typedef struct {
    gpio_num_t gpio;
    uint32_t   long_ms;
    bool       pressed;       // Estado estable (tras antirrebote)
    bool       long_sent;
    uint32_t   change_ms;     // Desde cuando el nivel leido es distinto del estable
    bool       raw_last;
    int64_t    press_start_us;
} button_t;

static button_t s_btn[BUTTON_COUNT] = {
    [BUTTON_SOS] = { .gpio = BOARD_BTN_SOS, .long_ms = CONFIG_SC_SOS_LONG_PRESS_MS },
    [BUTTON_AUX] = { .gpio = BOARD_BTN_AUX, .long_ms = CONFIG_SC_AUX_LONG_PRESS_MS },
};
static TaskHandle_t s_task = NULL;
static button_cb_t s_cb = NULL;
static void *s_cb_arg = NULL;

const char *buttons_name(button_id_t id)
{
    return (id == BUTTON_SOS) ? "SOS" : (id == BUTTON_AUX) ? "AUX" : "?";
}

const char *buttons_evt_name(button_evt_t evt)
{
    switch (evt) {
    case BUTTON_EVT_PRESS: return "PULSADO";
    case BUTTON_EVT_SHORT: return "CORTA";
    case BUTTON_EVT_LONG:  return "LARGA";
    default:               return "?";
    }
}

static void IRAM_ATTR isr_handler(void *arg)
{
    BaseType_t woken = pdFALSE;
    if (s_task != NULL) {
        vTaskNotifyGiveFromISR(s_task, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

static void emit(button_id_t id, button_evt_t evt)
{
    ESP_LOGI(TAG, "%s: %s", buttons_name(id), buttons_evt_name(evt));
    button_cb_t cb = s_cb;
    if (cb != NULL) {
        cb(id, evt, s_cb_arg);
    }
}

/* Devuelve true si algun boton necesita seguir muestreandose */
static bool poll_buttons(void)
{
    bool busy = false;
    for (int i = 0; i < BUTTON_COUNT; i++) {
        button_t *b = &s_btn[i];
        bool raw = gpio_get_level(b->gpio) == 0;   // Activo a nivel bajo

        if (raw != b->pressed) {
            b->change_ms = (raw == b->raw_last) ? b->change_ms + BTN_POLL_MS : 0;
            busy = true;
            if (b->change_ms >= BTN_DEBOUNCE_MS) {
                b->pressed = raw;
                b->change_ms = 0;
                if (raw) {
                    b->press_start_us = esp_timer_get_time();
                    b->long_sent = false;
                    emit(i, BUTTON_EVT_PRESS);
                } else if (!b->long_sent) {
                    emit(i, BUTTON_EVT_SHORT);
                }
            }
        } else {
            b->change_ms = 0;
        }
        b->raw_last = raw;

        if (b->pressed) {
            busy = true;
            uint32_t held_ms = (uint32_t)((esp_timer_get_time() - b->press_start_us) / 1000);
            if (!b->long_sent && held_ms >= b->long_ms) {
                b->long_sent = true;
                emit(i, BUTTON_EVT_LONG);
            }
        }
    }
    return busy;
}

static void buttons_task(void *arg)
{
    while (1) {
        // Sin botones activos se duerme hasta la siguiente interrupcion
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (poll_buttons()) {
            vTaskDelay(pdMS_TO_TICKS(BTN_POLL_MS));
        }
    }
}

esp_err_t buttons_init(button_cb_t cb, void *arg)
{
    buttons_set_callback(cb, arg);
    if (s_task != NULL) {
        return ESP_OK;
    }
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << BOARD_BTN_SOS) | (1ULL << BOARD_BTN_AUX),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,   // Ademas de la de 10k externa del SOS
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");

    if (xTaskCreate(buttons_task, "buttons", BTN_TASK_STACK, NULL, BTN_TASK_PRIO, &s_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {   // INVALID_STATE = ya instalado
        return err;
    }
    for (int i = 0; i < BUTTON_COUNT; i++) {
        ESP_RETURN_ON_ERROR(gpio_isr_handler_add(s_btn[i].gpio, isr_handler, NULL), TAG, "isr");
    }
    // Si se arranco con un boton pulsado (p. ej. despertar con SOS) se procesa ya
    xTaskNotifyGive(s_task);
    ESP_LOGI(TAG, "Botones listos: SOS=GPIO%d (larga %d ms), AUX=GPIO%d (larga %d ms)",
             BOARD_BTN_SOS, CONFIG_SC_SOS_LONG_PRESS_MS, BOARD_BTN_AUX, CONFIG_SC_AUX_LONG_PRESS_MS);
    return ESP_OK;
}

void buttons_set_callback(button_cb_t cb, void *arg)
{
    s_cb_arg = arg;
    s_cb = cb;
}

bool buttons_is_pressed(button_id_t id)
{
    return (id < BUTTON_COUNT) ? s_btn[id].pressed : false;
}
