#include "marcha_outbox.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_attr.h"
#include "esp_log.h"

static const char *TAG = "marcha_outbox";

/* La "firma" depende del tamano de la estructura: si cambia, lo guardado no se usa */
#define MARCHA_OUTBOX_MAGIC (0x5C0B0000u ^ ((uint32_t)MARCHA_OUTBOX_SLOTS << 12) ^ (uint32_t)MARCHA_OUTBOX_MSG_MAX)

typedef struct {
    uint32_t id;
    uint16_t len;
    uint8_t  urgent;
    char     json[MARCHA_OUTBOX_MSG_MAX];
} slot_t;

typedef struct {
    uint32_t magic;
    uint32_t next_id;
    uint32_t dropped;
    uint16_t count;
    slot_t   slot[MARCHA_OUTBOX_SLOTS];    // slot[0] = el siguiente que se envia
} outbox_rtc_t;

/* Sin inicializar a proposito: al encender contiene basura y se descarta por la firma */
static RTC_NOINIT_ATTR outbox_rtc_t s_box;
static SemaphoreHandle_t s_lock = NULL;

static bool slot_valid(const slot_t *s)
{
    return s->len > 0 && s->len < MARCHA_OUTBOX_MSG_MAX && s->json[s->len] == '\0' &&
           s->json[0] == '{' && strlen(s->json) == s->len;
}

static bool box_valid(void)
{
    if (s_box.magic != MARCHA_OUTBOX_MAGIC || s_box.count > MARCHA_OUTBOX_SLOTS) {
        return false;
    }
    for (int i = 0; i < s_box.count; i++) {
        if (!slot_valid(&s_box.slot[i])) {
            return false;
        }
    }
    return true;
}

esp_err_t marcha_outbox_init(void)
{
    if (s_lock != NULL) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (box_valid()) {
        if (s_box.count > 0) {
            ESP_LOGI(TAG, "Recuperados %u mensajes pendientes del arranque anterior", s_box.count);
        }
    } else {
        memset(&s_box, 0, sizeof(s_box));
        s_box.magic = MARCHA_OUTBOX_MAGIC;
        s_box.next_id = 1;
    }
    return ESP_OK;
}

/* Quita la posicion i desplazando el resto (la cola es pequena) */
static void remove_at(int i)
{
    if (i < 0 || i >= s_box.count) {
        return;
    }
    memmove(&s_box.slot[i], &s_box.slot[i + 1], (s_box.count - i - 1) * sizeof(slot_t));
    s_box.count--;
}

esp_err_t marcha_outbox_push(const char *json, bool urgent)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (json == NULL || json[0] != '{') {
        return ESP_ERR_INVALID_ARG;
    }
    size_t len = strlen(json);
    if (len >= MARCHA_OUTBOX_MSG_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_box.count == MARCHA_OUTBOX_SLOTS) {
        /* Llena: fuera el normal mas antiguo; si todos son urgentes, el urgente mas antiguo */
        int victim = 0;
        for (int i = 0; i < s_box.count; i++) {
            if (!s_box.slot[i].urgent) {
                victim = i;
                break;
            }
        }
        if (!urgent && s_box.slot[victim].urgent) {
            /* Todo urgente y llega uno normal: se descarta el nuevo */
            s_box.dropped++;
            xSemaphoreGive(s_lock);
            ESP_LOGW(TAG, "Cola llena de mensajes urgentes: se descarta la telemetria nueva");
            return ESP_ERR_NO_MEM;
        }
        remove_at(victim);
        s_box.dropped++;
        ESP_LOGW(TAG, "Cola llena: se descarta el mensaje mas antiguo");
    }

    int pos = s_box.count;
    if (urgent) {
        /* Detras de los urgentes que ya hubiera, delante de todos los normales */
        pos = 0;
        while (pos < s_box.count && s_box.slot[pos].urgent) {
            pos++;
        }
        memmove(&s_box.slot[pos + 1], &s_box.slot[pos], (s_box.count - pos) * sizeof(slot_t));
    }
    slot_t *s = &s_box.slot[pos];
    s->id = s_box.next_id++;
    if (s_box.next_id == 0) {
        s_box.next_id = 1;
    }
    s->urgent = urgent ? 1 : 0;
    s->len = (uint16_t)len;
    memcpy(s->json, json, len + 1);
    s_box.count++;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

bool marcha_outbox_peek(char *out, size_t out_len, uint32_t *id, bool *urgent)
{
    if (s_lock == NULL || out == NULL || out_len == 0) {
        return false;
    }
    bool found = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_box.count > 0) {
        const slot_t *s = &s_box.slot[0];
        strlcpy(out, s->json, out_len);
        if (id) *id = s->id;
        if (urgent) *urgent = s->urgent != 0;
        found = true;
    }
    xSemaphoreGive(s_lock);
    return found;
}

void marcha_outbox_remove(uint32_t id)
{
    if (s_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_box.count; i++) {
        if (s_box.slot[i].id == id) {
            remove_at(i);
            break;
        }
    }
    xSemaphoreGive(s_lock);
}

int marcha_outbox_count(void)
{
    if (s_lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_box.count;
    xSemaphoreGive(s_lock);
    return n;
}

uint32_t marcha_outbox_dropped(void)
{
    return s_box.dropped;
}
