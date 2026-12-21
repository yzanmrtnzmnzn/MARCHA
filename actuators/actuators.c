#include "actuators.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_check.h"
#include "board_pins.h"

static const char *TAG = "actuators";

#define ACT_QUEUE_LEN    6
#define ACT_TASK_STACK   2048
#define ACT_TASK_PRIO    5

const act_pattern_t ACT_PATTERN_OK        = { .repeat = 1, .on_ms = 100, .off_ms = 0,   .buzzer = true,  .motor = false };
const act_pattern_t ACT_PATTERN_CANCEL    = { .repeat = 1, .on_ms = 600, .off_ms = 0,   .buzzer = true,  .motor = false };
const act_pattern_t ACT_PATTERN_SOS       = { .repeat = 3, .on_ms = 300, .off_ms = 200, .buzzer = true,  .motor = true  };
const act_pattern_t ACT_PATTERN_SOS_SENT  = { .repeat = 1, .on_ms = 400, .off_ms = 0,   .buzzer = false, .motor = true  };
const act_pattern_t ACT_PATTERN_ATTENTION = { .repeat = 2, .on_ms = 80,  .off_ms = 120, .buzzer = true,  .motor = false };
const act_pattern_t ACT_PATTERN_ERROR     = { .repeat = 4, .on_ms = 60,  .off_ms = 60,  .buzzer = true,  .motor = false };

static QueueHandle_t s_queue = NULL;
static TaskHandle_t s_task = NULL;
static volatile bool s_busy = false;

static void outputs(bool buzzer, bool motor)
{
    gpio_set_level(BOARD_BUZZER, buzzer ? 1 : 0);
    gpio_set_level(BOARD_MOTOR, motor ? 1 : 0);
}

/* Espera ms o hasta que actuators_stop() avise. Devuelve true si se ha cortado. */
static bool wait_or_stop(uint32_t ms)
{
    return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms)) != 0;
}

static void actuators_task(void *arg)
{
    act_pattern_t p;
    while (1) {
        if (xQueueReceive(s_queue, &p, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        ulTaskNotifyTake(pdTRUE, 0);   // Descarta un stop antiguo
        s_busy = true;
        bool stopped = false;
        for (int i = 0; i < p.repeat && !stopped; i++) {
            outputs(p.buzzer, p.motor);
            stopped = wait_or_stop(p.on_ms);
            outputs(false, false);
            if (!stopped && i + 1 < p.repeat) {
                stopped = wait_or_stop(p.off_ms);
            }
        }
        if (!stopped) {
            vTaskDelay(pdMS_TO_TICKS(150));   // Separa dos avisos seguidos
        }
        s_busy = uxQueueMessagesWaiting(s_queue) > 0;
    }
}

esp_err_t actuators_init(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << BOARD_BUZZER) | (1ULL << BOARD_MOTOR),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");
    outputs(false, false);

    s_queue = xQueueCreate(ACT_QUEUE_LEN, sizeof(act_pattern_t));
    ESP_RETURN_ON_FALSE(s_queue != NULL, ESP_ERR_NO_MEM, TAG, "cola");
    if (xTaskCreate(actuators_task, "actuators", ACT_TASK_STACK, NULL, ACT_TASK_PRIO, &s_task) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Zumbador en GPIO%d y motor en GPIO%d", BOARD_BUZZER, BOARD_MOTOR);
    return ESP_OK;
}

bool actuators_is_ready(void)
{
    return s_task != NULL;
}

esp_err_t actuators_play(const act_pattern_t *pattern)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (pattern == NULL || pattern->repeat == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    s_busy = true;
    return (xQueueSend(s_queue, pattern, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

void actuators_stop(void)
{
    if (s_task == NULL) {
        return;
    }
    xQueueReset(s_queue);
    xTaskNotifyGive(s_task);
    outputs(false, false);
}

bool actuators_busy(void)
{
    return s_busy;
}
