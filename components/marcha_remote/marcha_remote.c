#include "marcha_remote.h"
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "avisos.h"
#include "marcha_reminders.h"
#include "marcha_tests.h"
#include "salidas_aviso.h"
#include "texto_oled.h"
#include "thingsboard.h"

static const char *TAG = "marcha_remote";

#define REMOTE_STACK        6144
#define REMOTE_PRIO         2       // Por debajo de botones, muestreo, control y red
#define REMOTE_PERIOD_MS    50
#define ORDERS_LEN          8
#define SAMPLES_LEN         100     // 2 s a 50 Hz

#define AVISO_AWAKE_MS      600000  // Despierta como mucho 10 min esperando la confirmacion
#define ALARM_AWAKE_S       180     // No dormirse si falta menos de esto para una alarma
#define ALARM_WAKE_LEAD_S   90      // Antelacion minima al despertar (arranque + WiFi + hora)
#define ALARM_WAKE_LEAD_DIV 50      // Mas un 2 %: el reloj RTC se desvia mientras duerme

typedef struct {
    int64_t  t_ms;
    float    force_n;
    uint32_t apoyos;
} sample_t;

static QueueHandle_t s_orders = NULL;
static QueueHandle_t s_samples = NULL;
static SemaphoreHandle_t s_text_lock = NULL;
static char s_text[TB_BYTES_TEXTO + 1];

/* Estado que leen otras tareas (cada variable la escribe solo una) */
static volatile uint32_t s_aviso_id = 0;
static volatile uint32_t s_confirm_id = 0;
static volatile bool s_blocked = false;
static volatile bool s_test_active = false;
static volatile bool s_busy = false;
static volatile int32_t s_next_alarm_s = -1;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* ------------------------------------------------------------------ entradas (tarea MQTT) */

static bool on_order(const orden_tb_t *orden)
{
    if (xQueueSend(s_orders, orden, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Cola de ordenes llena");
        return false;
    }
    return true;
}

static bool on_rpc(const char *json, size_t len, const char *reply_topic)
{
    return marcha_tests_rpc(json, len, reply_topic) || marcha_reminders_rpc(json, len, reply_topic);
}

/* ------------------------------------------------------------------ tarea */

static void show_text(const char *text)
{
    xSemaphoreTake(s_text_lock, portMAX_DELAY);
    strlcpy(s_text, text, sizeof(s_text));
    xSemaphoreGive(s_text_lock);
}

static void remote_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    uint32_t last_id = 0;
    int64_t aviso_since = 0;

    while (1) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(REMOTE_PERIOD_MS));

        avisos_bloquear(s_blocked || marcha_tests_active());

        orden_tb_t orden;
        while (xQueueReceive(s_orders, &orden, 0) == pdTRUE) {
            aplicar_orden(&orden);
        }
        uint32_t confirm = s_confirm_id;
        if (confirm != 0) {
            s_confirm_id = 0;
            if (confirm == aviso_actual()) {
                detener_aviso();
            }
        }

        marcha_reminders_tick(now_ms());

        sample_t m;
        while (xQueueReceive(s_samples, &m, 0) == pdTRUE) {
            marcha_tests_sample(m.t_ms, m.force_n, m.apoyos);
        }
        marcha_tests_tick(now_ms());

        const int64_t t = now_ms();
        const uint32_t id = aviso_actual();
        if (id != last_id) {
            last_id = id;
            aviso_since = t;
        }
#if CONFIG_MARCHA_AVISO_MAX_S > 0
        if (id != 0 && t - aviso_since >= CONFIG_MARCHA_AVISO_MAX_S * 1000LL &&
            (aviso_pide_zumbador() || aviso_pide_vibrador())) {
            ESP_LOGW(TAG, "Aviso sin confirmar: se apagan el zumbador y el motor");
            silenciar_aviso();
        }
#endif
        s_aviso_id = aviso_actual();
        s_test_active = marcha_tests_active();
        const int32_t next = marcha_reminders_next_s();
        s_next_alarm_s = next;
        s_busy = marcha_tests_busy() || marcha_reminders_busy() ||
                 (id != 0 && t - aviso_since < AVISO_AWAKE_MS) ||
                 (next >= 0 && next <= ALARM_AWAKE_S);
    }
}

/* ------------------------------------------------------------------ API */

esp_err_t marcha_remote_start(void)
{
    if (s_orders != NULL) {
        return ESP_OK;
    }
    s_orders = xQueueCreate(ORDERS_LEN, sizeof(orden_tb_t));
    s_samples = xQueueCreate(SAMPLES_LEN, sizeof(sample_t));
    s_text_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_orders && s_samples && s_text_lock, ESP_ERR_NO_MEM, TAG, "sin memoria");

    iniciar_avisos(show_text);
    ESP_RETURN_ON_ERROR(marcha_reminders_init(), TAG, "alarmas");
    ESP_RETURN_ON_ERROR(marcha_tests_init(), TAG, "tests");
    thingsboard_set_order_receiver(on_order);
    thingsboard_set_rpc_extension(on_rpc);

    ESP_RETURN_ON_FALSE(xTaskCreate(remote_task, "remote", REMOTE_STACK, NULL, REMOTE_PRIO, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "tarea");
    return ESP_OK;
}

void marcha_remote_set_sensors(bool force, bool motion)
{
    marcha_tests_set_sensors(force, motion);
}

void marcha_remote_sample(float force_n, uint32_t apoyos)
{
    if (!s_test_active) {
        return;
    }
    const sample_t m = { .t_ms = now_ms(), .force_n = force_n, .apoyos = apoyos };
    xQueueSend(s_samples, &m, 0);   // Si se llena se pierde la muestra; el contador es acumulado
}

void marcha_remote_set_blocked(bool blocked)
{
    s_blocked = blocked;
}

uint32_t marcha_remote_aviso_id(void)
{
    return s_aviso_id;
}

void marcha_remote_confirm(uint32_t id)
{
    s_confirm_id = id;
}

bool marcha_remote_get_text(char filas[MARCHA_REMOTE_FILAS][17])
{
    _Static_assert(COLUMNAS_OLED == 16, "Las filas de marcha_remote son de 16 caracteres");
    if (s_text_lock == NULL || s_aviso_id == 0) {
        return false;
    }
    xSemaphoreTake(s_text_lock, portMAX_DELAY);
    const char *p = s_text;
    const bool hay = p[0] != '\0';
    for (int i = 0; i < MARCHA_REMOTE_FILAS; i++) {
        p = preparar_fila_oled(p, filas[i]);
    }
    xSemaphoreGive(s_text_lock);
    return hay;
}

void marcha_remote_get_outputs(bool *zumbador, bool *motor)
{
    *zumbador = aviso_pide_zumbador();
    *motor = aviso_pide_vibrador();
}

bool marcha_remote_busy(void)
{
    return s_busy;
}

uint32_t marcha_remote_sleep_limit_s(void)
{
    const int32_t next = s_next_alarm_s;
    if (next < 0) {
        return 0;
    }
    const int32_t left = next - ALARM_WAKE_LEAD_S - next / ALARM_WAKE_LEAD_DIV;
    return left > 1 ? (uint32_t)left : 1;
}
