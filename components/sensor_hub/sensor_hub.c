#include "sensor_hub.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"

#include "app_events.h"
#include "actuators.h"
#include "board_pins.h"
#include "buttons.h"
#include "fsr.h"
#include "gait.h"
#include "gps.h"
#include "imu.h"
#include "oled_display.h"
#include "marcha_outbox.h"
#include "marcha_remote.h"
#include "power_manager.h"
#include "thingsboard.h"
#include "time_sync.h"

static const char *TAG = "sensor_hub";

/* ------------------------------------------------------------------ parametros */

#define SAMPLING_STACK      4096
#define CONTROL_STACK       6144
#define NET_STACK           4096
#define SAMPLING_PRIO       6
#define CONTROL_PRIO        5
#define NET_PRIO            3

#define CONTROL_TICK_MS     100
#define UI_PERIOD_MS        1000
#define EVENT_QUEUE_LEN     8

#define GPS_PROBE_MS        5000    // GPS encendido al arrancar para comprobar que responde
#define GPS_CMD_DELAY_MS    1000    // Espera tras encenderlo antes de mandarle comandos
#define GPS_FRESH_S         10      // Una posicion de hace menos de esto se considera actual
#define PMTK_RMC_GGA_GSV    "PMTK314,0,1,0,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0"

#define GRIP_COUNTDOWN_MS   3000
#define GRIP_RESULT_MS      5000

#define IMU_REINIT_ERRORS   250     // ~5 s de lecturas fallidas seguidas -> reiniciar el IMU
#define SLEEP_WARN_S        10      // Aviso en la pantalla antes de dormir
#define AVISO_CONFIRM_MS    1000    // AUX mantenido para confirmar un aviso remoto
#define NET_GAP_MS          200     // Pausa entre publicaciones (limites de ThingsBoard Cloud)
#define STATS_SAVE_WINDOWS  10      // Guardar apoyos_total en NVS cada N ventanas
#define STATS_NVS_NS        "sc_stats"
#define STATS_NVS_KEY       "apoyos_total"

#define WINDOW_MS   ((uint32_t)CONFIG_MARCHA_TELEMETRY_PERIOD_S * 1000u)
#define SOS_RESEND_MS ((uint32_t)CONFIG_MARCHA_SOS_RESEND_S * 1000u)
#define SOS_DURATION_MS ((uint32_t)CONFIG_MARCHA_SOS_DURATION_S * 1000u)
#define GRIP_MEASURE_MS ((uint32_t)CONFIG_MARCHA_GRIP_TEST_S * 1000u)

#if CONFIG_MARCHA_DEEP_SLEEP_ENABLE
#define SLEEP_FEATURE true
#else
#define SLEEP_FEATURE false
#endif

/* ------------------------------------------------------------------ estado */

typedef struct {
    button_id_t  id;
    button_evt_t evt;
} hub_event_t;

typedef enum {
    GRIP_IDLE = 0,
    GRIP_COUNTDOWN,
    GRIP_MEASURE,
    GRIP_RESULT,
} grip_state_t;

/* Ultima posicion conocida: sobrevive al deep sleep (no a quitar la alimentacion) */
typedef struct {
    bool   valid;
    double lat, lon;
    float  hdop;
    int    sats;
    time_t when;      // time() del fix (la hora del sistema sigue contando dormido)
} last_pos_t;

static RTC_DATA_ATTR last_pos_t s_last_pos;

static struct {
    bool imu, fsr, gps, buttons, actuators;
} s_mod;

static SemaphoreHandle_t s_lock = NULL;      // gait, ultimas lecturas, apoyos_total, agarre
static SemaphoreHandle_t s_ui_lock = NULL;   // Escritura en la OLED
static QueueHandle_t s_events = NULL;
static TaskHandle_t s_net_task = NULL;

static gait_state_t s_gait;
static imu_sample_t s_last_imu;
static bool s_last_imu_ok = false;
static fsr_reading_t s_last_fsr;
static bool s_last_fsr_ok = false;
static uint32_t s_apoyos_total = 0;
static uint32_t s_apoyos_saved = 0;

static volatile uint32_t s_last_activity_ms = 0;
static volatile bool s_paused = false;        // Muestreo parado (preparando el deep sleep)
static volatile bool s_grip_busy = false;     // Prueba de agarre: no se cuentan apoyos
static volatile bool s_grip_measuring = false;
static int s_grip_max_mv = 0;
static float s_grip_max_pct = -1.0f;

static grip_state_t s_grip = GRIP_IDLE;
static uint32_t s_grip_t0 = 0;
static char s_grip_result[17] = "";

static bool s_sos_active = false;
static uint32_t s_sos_start_ms = 0;
static uint32_t s_sos_next_ms = 0;
static bool s_sos_fix_sent = false;

static uint32_t s_boot_ms = 0;
static bool s_gps_probe_done = false;
static bool s_gps_present = false;
static bool s_gps_cmd_pending = false;
static uint32_t s_gps_cmd_at = 0;

static volatile bool s_auto_sleep = false;
static sensor_hub_sleep_veto_t s_veto = NULL;
static volatile bool s_portal_mode = false;
static volatile bool s_attrs_pending = true;
static int s_sleep_in_s = -1;

static int s_ui_page = 0;
static char s_ui_cache[8][17];
static char s_ui_msg[17] = "";
static uint32_t s_ui_msg_until = 0;

/* Avisos remotos: que se ha pedido a actuators y la pulsacion de AUX que los confirma */
static bool s_aviso_buzzer = false;
static bool s_aviso_motor = false;
static bool s_aux_prev = false;
static bool s_aux_is_aviso = false;     // La pulsacion en curso es para un aviso: no cambia de pantalla
static uint32_t s_aux_aviso_id = 0;
static uint32_t s_aux_since = 0;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* t ya ha llegado a 'deadline' (aritmetica modular de 32 bits) */
static inline bool reached(uint32_t t, uint32_t deadline)
{
    return (int32_t)(t - deadline) >= 0;
}

static void touch_activity(void)
{
    s_last_activity_ms = now_ms();
}

/* ------------------------------------------------------------------ JSON */

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    bool   ok;
    bool   first;
    bool   has_ts;
} jb_t;

static void jb_raw(jb_t *j, const char *fmt, ...)
{
    if (!j->ok) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(j->buf + j->len, j->cap - j->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= j->cap - j->len) {
        j->ok = false;
        return;
    }
    j->len += (size_t)n;
}

/* with_ts: formato {"ts":ms,"values":{...}} si la hora es valida (telemetria guardada en la
   cola se dibuja en el momento en que se midio, no en el que se envia) */
static void jb_begin(jb_t *j, char *buf, size_t cap, bool with_ts)
{
    j->buf = buf;
    j->cap = cap;
    j->len = 0;
    j->ok = true;
    j->first = true;
    int64_t ts = with_ts ? time_sync_now_ms() : -1;
    j->has_ts = ts > 0;
    if (j->has_ts) {
        jb_raw(j, "{\"ts\":%lld,\"values\":{", (long long)ts);
    } else {
        jb_raw(j, "{");
    }
}

static void jb_key(jb_t *j, const char *key)
{
    jb_raw(j, "%s\"%s\":", j->first ? "" : ",", key);
    j->first = false;
}

static void jb_int(jb_t *j, const char *key, long long v)
{
    jb_key(j, key);
    jb_raw(j, "%lld", v);
}

static void jb_float(jb_t *j, const char *key, double v, int decimals)
{
    if (!isfinite(v)) {
        return;
    }
    jb_key(j, key);
    jb_raw(j, "%.*f", decimals, v);
}

static void jb_bool(jb_t *j, const char *key, bool v)
{
    jb_key(j, key);
    jb_raw(j, "%s", v ? "true" : "false");
}

/* Solo para textos internos (sin comillas ni barras) */
static void jb_str(jb_t *j, const char *key, const char *v)
{
    jb_key(j, key);
    jb_raw(j, "\"%s\"", v);
}

static bool jb_end(jb_t *j)
{
    jb_raw(j, "%s", j->has_ts ? "}}" : "}");
    return j->ok;
}

static void enqueue(jb_t *j, bool urgent)
{
    if (!jb_end(j)) {
        ESP_LOGE(TAG, "Mensaje demasiado largo: no se envia");
        return;
    }
    esp_err_t err = marcha_outbox_push(j->buf, urgent);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo encolar el mensaje (%s)", esp_err_to_name(err));
    }
    if (s_net_task != NULL) {
        xTaskNotifyGive(s_net_task);
    }
}

/* ------------------------------------------------------------------ estadisticas en NVS */

static void stats_load(void)
{
    nvs_handle_t h;
    if (nvs_open(STATS_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint32_t v = 0;
    if (nvs_get_u32(h, STATS_NVS_KEY, &v) == ESP_OK) {
        s_apoyos_total = v;
        s_apoyos_saved = v;
    }
    nvs_close(h);
}

static void stats_save(void)
{
    uint32_t total;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    total = s_apoyos_total;
    xSemaphoreGive(s_lock);
    if (total == s_apoyos_saved) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(STATS_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_u32(h, STATS_NVS_KEY, total) == ESP_OK && nvs_commit(h) == ESP_OK) {
        s_apoyos_saved = total;
    }
    nvs_close(h);
}

/* esp_restart() (portal sin uso, OTA...) tambien guarda el contador */
static void on_shutdown(void)
{
    stats_save();
}

/* ------------------------------------------------------------------ muestreo */

static void sampling_task(void *arg)
{
    TickType_t period = pdMS_TO_TICKS(CONFIG_MARCHA_SAMPLE_PERIOD_MS);
    if (period == 0) {
        period = 1;
    }
    TickType_t wake = xTaskGetTickCount();
    int imu_errors = 0;

    while (1) {
        vTaskDelayUntil(&wake, period);
        if (s_paused) {
            continue;
        }
        const uint32_t t = now_ms();
        gait_input_t in = { .t_ms = t, .has_imu = false, .acc_mag_g = 0.0f, .load_pct = -1.0f };

        imu_sample_t imu;
        bool imu_ok = false;
        if (s_mod.imu) {
            imu_ok = (imu_read(&imu) == ESP_OK);
            if (imu_ok) {
                in.has_imu = true;
                in.acc_mag_g = imu_accel_magnitude(&imu);
                imu_errors = 0;
            } else if (++imu_errors >= IMU_REINIT_ERRORS) {
                ESP_LOGW(TAG, "El IMU no responde: se reinicia");
                imu_init();
                imu_errors = 0;
            }
        }

        fsr_reading_t fr;
        bool fsr_ok = false;
        if (s_mod.fsr) {
            fsr_ok = (fsr_read(&fr) == ESP_OK);
            if (fsr_ok) {
                in.load_pct = fr.load_pct;   // -1 sin calibrar: el algoritmo usa el IMU
            }
        }

        bool apoyo = false, moving = false;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (!s_grip_busy) {
            apoyo = gait_update(&s_gait, &in);
            moving = gait_is_moving(&s_gait);
            if (apoyo) {
                s_apoyos_total++;
            }
        }
        if (imu_ok) {
            s_last_imu = imu;
            s_last_imu_ok = true;
        }
        if (fsr_ok) {
            s_last_fsr = fr;
            s_last_fsr_ok = true;
            if (s_grip_measuring) {
                if (fr.mv > s_grip_max_mv) {
                    s_grip_max_mv = fr.mv;
                }
                if (fr.load_pct > s_grip_max_pct) {
                    s_grip_max_pct = fr.load_pct;
                }
            }
        }
        const uint32_t remote_apoyos = s_apoyos_total;
        xSemaphoreGive(s_lock);

        float force_n = NAN;
#if CONFIG_MARCHA_TEST_FORCE_READY
        if (fsr_ok && fr.load_pct >= 0.0f) {
            force_n = fr.load_pct * CONFIG_MARCHA_FSR_FULL_SCALE_N / 100.0f;
        }
#endif
        marcha_remote_sample(force_n, remote_apoyos);

        if (apoyo || moving) {
            s_last_activity_ms = t;
        }
    }
}

/* ------------------------------------------------------------------ avisos remotos */

static bool aviso_blocked(void)
{
    return s_sos_active || s_grip != GRIP_IDLE;
}

/* Un SOS o una prueba de agarre necesitan los actuadores: corta el aviso que estuviera sonando */
static void aviso_release_outputs(void)
{
    marcha_remote_set_blocked(true);
    if (s_aviso_buzzer || s_aviso_motor) {
        actuators_stop();
        s_aviso_buzzer = false;
        s_aviso_motor = false;
    }
}

static void aviso_outputs(void)
{
    const bool blocked = aviso_blocked();
    marcha_remote_set_blocked(blocked);
    if (!s_mod.actuators) {
        return;
    }
    bool buzzer = false, motor = false;
    if (!blocked) {
        marcha_remote_get_outputs(&buzzer, &motor);
    }
    if (buzzer == s_aviso_buzzer && motor == s_aviso_motor) {
        return;
    }
    if (s_aviso_buzzer || s_aviso_motor) {
        actuators_stop();
    }
    if (buzzer || motor) {
        /* Continuo hasta actuators_stop(): 255 pulsos de 60 s sin pausa */
        const act_pattern_t p = { .repeat = 255, .on_ms = 60000, .off_ms = 0, .buzzer = buzzer, .motor = motor };
        if (actuators_play(&p) != ESP_OK) {
            return;   // Cola llena: se reintenta en la siguiente vuelta
        }
    }
    s_aviso_buzzer = buzzer;
    s_aviso_motor = motor;
}

/* AUX mantenido 1 s confirma el aviso. El componente buttons no cambia: solo se lee su estado. */
static void aviso_tick(uint32_t t)
{
    aviso_outputs();

    const bool pressed = s_mod.buttons && buttons_is_pressed(BUTTON_AUX);
    const uint32_t id = aviso_blocked() ? 0 : marcha_remote_aviso_id();
    if (pressed && !s_aux_prev) {
        s_aux_is_aviso = (id != 0);
        s_aux_aviso_id = id;
        s_aux_since = t;
    } else if (pressed && s_aux_aviso_id != 0 && id == s_aux_aviso_id &&
               reached(t, s_aux_since + AVISO_CONFIRM_MS)) {
        marcha_remote_confirm(id);
        s_aux_aviso_id = 0;
        ESP_LOGI(TAG, "Aviso confirmado con AUX");
    }
    s_aux_prev = pressed;
}

/* ------------------------------------------------------------------ GPS */

static void gps_on(uint32_t t)
{
    if (!s_mod.gps || gps_is_powered()) {
        return;
    }
    gps_power(true);
    s_gps_cmd_pending = true;
    s_gps_cmd_at = t + GPS_CMD_DELAY_MS;
}

static void gps_off_if_unused(void)
{
#if !CONFIG_MARCHA_GPS_ALWAYS_ON
    if (s_mod.gps && gps_is_powered() && !s_sos_active) {
        gps_power(false);
        s_gps_cmd_pending = false;
    }
#endif
}

/* Posicion actual si el GPS tiene fix; si no, la ultima conocida. Devuelve false si no hay ninguna. */
static bool get_position(last_pos_t *pos, bool *fresh, int *age_s, int *in_view)
{
    *fresh = false;
    *age_s = -1;
    *in_view = -1;
    if (s_mod.gps && gps_is_powered()) {
        nmea_fix_t fx = { 0 };
        bool valid = gps_get_fix(&fx);
        *in_view = fx.sats_in_view;
        int age = gps_fix_age_s();
        if (valid && age >= 0 && age <= GPS_FRESH_S) {
            pos->valid = true;
            pos->lat = fx.lat_deg;
            pos->lon = fx.lon_deg;
            pos->hdop = fx.hdop;
            pos->sats = fx.satellites;
            *fresh = true;
            *age_s = age;
            return true;
        }
    }
    if (s_last_pos.valid) {
        *pos = s_last_pos;
        time_t now = time(NULL);
        *age_s = (now >= s_last_pos.when) ? (int)(now - s_last_pos.when) : -1;
        return true;
    }
    return false;
}

static void gps_tick(uint32_t t)
{
    if (!s_mod.gps) {
        return;
    }
    if (s_gps_cmd_pending && reached(t, s_gps_cmd_at)) {
        /* Sin pila de respaldo el GPS olvida la configuracion al apagarlo */
        gps_send_command(PMTK_RMC_GGA_GSV);
        s_gps_cmd_pending = false;
    }
    if (!s_gps_probe_done && reached(t, s_boot_ms + GPS_PROBE_MS)) {
        gps_stats_t st;
        gps_get_stats(&st);
        s_gps_present = (st.last_rx_us != 0);
        s_gps_probe_done = true;
        if (s_gps_present) {
            ESP_LOGI(TAG, "GPS detectado (%u frases validas)", (unsigned)st.sentences_ok);
        } else {
            ESP_LOGW(TAG, "El GPS no envia datos: revisa TX del GPS -> GPIO%d", BOARD_GPS_RX);
        }
        gps_off_if_unused();          // Ahorro: solo se enciende durante un SOS
        s_attrs_pending = true;       // Publicar gps_presente
        if (s_net_task) {
            xTaskNotifyGive(s_net_task);
        }
    }
    if (gps_is_powered()) {
        nmea_fix_t fx = { 0 };
        if (gps_get_fix(&fx)) {
            s_last_pos.valid = true;
            s_last_pos.lat = fx.lat_deg;
            s_last_pos.lon = fx.lon_deg;
            s_last_pos.hdop = fx.hdop;
            s_last_pos.sats = fx.satellites;
            s_last_pos.when = time(NULL);
        }
    }
}

/* ------------------------------------------------------------------ SOS */

static void send_sos(const char *evento)
{
    char buf[MARCHA_OUTBOX_MSG_MAX];
    jb_t j;
    jb_begin(&j, buf, sizeof(buf), true);
    jb_bool(&j, "sos", true);
    jb_str(&j, "sos_origen", "boton");
    jb_str(&j, "sos_evento", evento);

    last_pos_t pos;
    bool fresh;
    int age_s, in_view;
    bool have = get_position(&pos, &fresh, &age_s, &in_view);
    jb_bool(&j, "gps_valido", fresh);
    if (have) {
        jb_float(&j, "lat", pos.lat, 6);
        jb_float(&j, "lon", pos.lon, 6);
        if (age_s >= 0) {
            jb_int(&j, "gps_edad_s", age_s);
        }
        jb_int(&j, "gps_sat", pos.sats);
        jb_float(&j, "gps_hdop", pos.hdop, 1);
        char maps[64];
        snprintf(maps, sizeof(maps), "https://maps.google.com/?q=%.6f,%.6f", pos.lat, pos.lon);
        jb_str(&j, "maps", maps);
    }
    if (in_view >= 0) {
        jb_int(&j, "gps_vista", in_view);
    }
    enqueue(&j, true);
    ESP_LOGW(TAG, "SOS (%s): %s", evento,
             have ? (fresh ? "con posicion actual" : "con la ultima posicion conocida") : "sin posicion");
}

static void sos_start(uint32_t t)
{
    bool repeat = s_sos_active;
    s_sos_active = true;
    aviso_release_outputs();
    s_sos_start_ms = t;
    s_sos_next_ms = t + SOS_RESEND_MS;
    if (!repeat) {
        s_sos_fix_sent = false;
    }
    if (s_mod.actuators) {
        actuators_play(&ACT_PATTERN_SOS);
    }
    gps_on(t);
    send_sos(repeat ? "repetido" : "inicio");
}

static void sos_stop(const char *reason)
{
    if (!s_sos_active) {
        return;
    }
    s_sos_active = false;
    char buf[MARCHA_OUTBOX_MSG_MAX];
    jb_t j;
    jb_begin(&j, buf, sizeof(buf), true);
    jb_bool(&j, "sos", false);
    jb_str(&j, "sos_evento", reason);
    enqueue(&j, true);
    if (s_mod.actuators) {
        actuators_play(&ACT_PATTERN_CANCEL);
    }
    gps_off_if_unused();
    ESP_LOGW(TAG, "SOS terminado (%s)", reason);
}

static void sos_tick(uint32_t t)
{
    if (!s_sos_active) {
        return;
    }
    if (!s_sos_fix_sent && s_mod.gps && gps_is_powered()) {
        nmea_fix_t fx = { 0 };
        if (gps_get_fix(&fx)) {
            /* Primera posicion buena del SOS: se manda ya, sin esperar al siguiente reenvio */
            s_sos_fix_sent = true;
            send_sos("posicion");
            s_sos_next_ms = t + SOS_RESEND_MS;
        }
    }
    if (reached(t, s_sos_next_ms)) {
        send_sos("posicion");
        s_sos_next_ms = t + SOS_RESEND_MS;
    }
    if (reached(t, s_sos_start_ms + SOS_DURATION_MS)) {
        sos_stop("tiempo");
    }
}

/* ------------------------------------------------------------------ prueba de agarre */

static void ui_message(const char *text, uint32_t ms)
{
    strlcpy(s_ui_msg, text, sizeof(s_ui_msg));
    s_ui_msg_until = now_ms() + ms;
}

static void grip_start(uint32_t t)
{
    if (!s_mod.fsr) {
        if (s_mod.actuators) {
            actuators_play(&ACT_PATTERN_ERROR);
        }
        ui_message("FSR no presente", 3000);
        return;
    }
    aviso_release_outputs();
    s_grip = GRIP_COUNTDOWN;
    s_grip_t0 = t;
    s_grip_busy = true;
    if (s_mod.actuators) {
        actuators_play(&ACT_PATTERN_ATTENTION);
    }
    ESP_LOGI(TAG, "Prueba de agarre: aprieta la empunadura al oir el pitido");
}

static void grip_cancel(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_grip_measuring = false;
    s_grip_busy = false;
    xSemaphoreGive(s_lock);
    s_grip = GRIP_IDLE;
    if (s_mod.actuators) {
        actuators_stop();
    }
    ui_message("Prueba cancelada", 3000);
}

static void grip_tick(uint32_t t)
{
    switch (s_grip) {
    case GRIP_COUNTDOWN:
        if (reached(t, s_grip_t0 + GRIP_COUNTDOWN_MS)) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_grip_max_mv = 0;
            s_grip_max_pct = -1.0f;
            s_grip_measuring = true;
            xSemaphoreGive(s_lock);
            s_grip = GRIP_MEASURE;
            s_grip_t0 = t;
            if (s_mod.actuators) {
                actuators_play(&ACT_PATTERN_OK);
            }
        }
        break;
    case GRIP_MEASURE:
        if (reached(t, s_grip_t0 + GRIP_MEASURE_MS)) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_grip_measuring = false;
            s_grip_busy = false;
            int mv = s_grip_max_mv;
            float pct = s_grip_max_pct;
            xSemaphoreGive(s_lock);

            char buf[MARCHA_OUTBOX_MSG_MAX];
            jb_t j;
            jb_begin(&j, buf, sizeof(buf), true);
            jb_int(&j, "agarre_max_mv", mv);
            if (pct >= 0.0f) {
                jb_float(&j, "agarre_max_pct", pct, 1);
                snprintf(s_grip_result, sizeof(s_grip_result), "Agarre: %.0f %%", pct);
            } else {
                snprintf(s_grip_result, sizeof(s_grip_result), "Agarre: %d mV", mv);
            }
            enqueue(&j, false);
            ESP_LOGI(TAG, "Prueba de agarre: maximo %d mV (%.1f %%)", mv, pct);
            s_grip = GRIP_RESULT;
            s_grip_t0 = t;
            if (s_mod.actuators) {
                actuators_play(&ACT_PATTERN_CANCEL);   // Pitido largo = fin
            }
        }
        break;
    case GRIP_RESULT:
        if (reached(t, s_grip_t0 + GRIP_RESULT_MS)) {
            s_grip = GRIP_IDLE;
        }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ botones */

static void on_button(button_id_t id, button_evt_t evt, void *arg)
{
    /* Se ejecuta en la tarea de botones: solo se encola */
    touch_activity();
    if (evt == BUTTON_EVT_PRESS) {
        return;
    }
    hub_event_t ev = { .id = id, .evt = evt };
    if (xQueueSend(s_events, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Cola de botones llena: se pierde %s %s", buttons_name(id), buttons_evt_name(evt));
    }
}

static void handle_button(const hub_event_t *ev, uint32_t t)
{
    if (ev->id == BUTTON_SOS) {
        if (ev->evt == BUTTON_EVT_LONG) {
            if (s_grip == GRIP_COUNTDOWN || s_grip == GRIP_MEASURE) {
                grip_cancel();
            }
            sos_start(t);
        } else if (ev->evt == BUTTON_EVT_SHORT && !s_sos_active) {
            char hint[17];
            snprintf(hint, sizeof(hint), "SOS: manten %d s", (CONFIG_SC_SOS_LONG_PRESS_MS + 999) / 1000);
            ui_message(hint, 3000);
        }
        return;
    }

    /* AUX con un aviso remoto en pantalla: solo sirve para confirmarlo (ver aviso_tick) */
    if (s_aux_is_aviso || (!aviso_blocked() && marcha_remote_aviso_id() != 0)) {
        s_aux_is_aviso = false;
        return;
    }

    /* AUX */
    if (ev->evt == BUTTON_EVT_SHORT) {
        if (s_sos_active) {
            sos_stop("cancelado");
        } else if (s_grip == GRIP_COUNTDOWN || s_grip == GRIP_MEASURE) {
            grip_cancel();
        } else {
            s_ui_page ^= 1;   // Cambia de pantalla: marcha <-> sistema
        }
    } else if (ev->evt == BUTTON_EVT_LONG) {
        if (!s_sos_active && s_grip == GRIP_IDLE) {
            grip_start(t);
        }
    }
}

/* ------------------------------------------------------------------ telemetria */

static void send_window(uint32_t t)
{
    gait_window_t w;
    imu_sample_t imu;
    fsr_reading_t fr;
    bool imu_ok, fsr_ok;
    uint32_t total;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    gait_take_window(&s_gait, t, &w);
    imu = s_last_imu;
    imu_ok = s_last_imu_ok;
    fr = s_last_fsr;
    fsr_ok = s_last_fsr_ok;
    total = s_apoyos_total;
    xSemaphoreGive(s_lock);

    char buf[MARCHA_OUTBOX_MSG_MAX];
    jb_t j;
    jb_begin(&j, buf, sizeof(buf), true);
    jb_int(&j, "apoyos", w.apoyos);
    jb_int(&j, "apoyos_marcha", w.apoyos_marcha);
    jb_float(&j, "t_marcha_s", w.t_marcha_s, 1);
    jb_int(&j, "paradas", w.paradas);
    jb_float(&j, "tramo_max_s", w.tramo_max_s, 1);
    /* Las medias solo se envian si hay datos: un -1 estropearia las medias de ThingsBoard */
    if (w.n_intervalos > 0) {
        jb_float(&j, "cadencia_apm", w.cadencia_apm, 1);
        jb_float(&j, "intervalo_ms", w.intervalo_ms, 0);
    }
    if (w.variab_pct >= 0.0f) {
        jb_float(&j, "variab_pct", w.variab_pct, 1);
    }
    if (w.n_cargas > 0) {
        jb_float(&j, "carga_media_pct", w.carga_media_pct, 1);
        jb_float(&j, "carga_max_pct", w.carga_max_pct, 1);
    }
    jb_float(&j, "activo_s", w.activo_s, 1);
    jb_int(&j, "apoyos_total", total);
    if (imu_ok) {
        jb_float(&j, "acc_g", imu_accel_magnitude(&imu), 3);
        if (imu_has_gyro()) {
            jb_float(&j, "gyro_dps", sqrtf(imu.gx * imu.gx + imu.gy * imu.gy + imu.gz * imu.gz), 1);
        }
    }
    if (fsr_ok) {
        jb_int(&j, "fsr_mv", fr.mv);
        if (fr.load_pct >= 0.0f) {
            jb_float(&j, "carga_pct", fr.load_pct, 1);
        }
    }
    enqueue(&j, false);

    ESP_LOGI(TAG, "Ventana %lu s: %lu apoyos (%lu marcha), %.1f s caminando, %lu paradas, cadencia %.1f/min",
             (unsigned long)(w.window_ms / 1000), (unsigned long)w.apoyos, (unsigned long)w.apoyos_marcha,
             w.t_marcha_s, (unsigned long)w.paradas, w.cadencia_apm);
}

static esp_err_t publish_attributes(void)
{
    char buf[MARCHA_OUTBOX_MSG_MAX];
    jb_t j;
    jb_begin(&j, buf, sizeof(buf), false);
    jb_str(&j, "imu_chip", s_mod.imu ? imu_chip_name() : "ninguno");
    jb_bool(&j, "imu_giroscopio", s_mod.imu && imu_has_gyro());
    jb_bool(&j, "fsr_presente", s_mod.fsr);
    jb_bool(&j, "fsr_calibrado", s_mod.fsr && fsr_is_calibrated());
    if (s_mod.fsr && fsr_is_calibrated()) {
        int z, f;
        fsr_get_calibration(&z, &f);
        jb_int(&j, "fsr_cero_mv", z);
        jb_int(&j, "fsr_lleno_mv", f);
    }
    jb_str(&j, "fuente_apoyos", (s_mod.fsr && fsr_is_calibrated()) ? "fsr" : (s_mod.imu ? "imu" : "ninguna"));
    if (s_gps_probe_done) {
        jb_bool(&j, "gps_presente", s_gps_present);
    }
    jb_str(&j, "causa_arranque", power_manager_boot_cause_str());
    jb_int(&j, "despertares", power_manager_wake_count());
    jb_bool(&j, "deep_sleep", SLEEP_FEATURE && s_auto_sleep && s_mod.imu);
    jb_int(&j, "sleep_inactividad_s", CONFIG_MARCHA_SLEEP_IDLE_S);
    jb_int(&j, "telemetria_s", CONFIG_MARCHA_TELEMETRY_PERIOD_S);
    jb_int(&j, "cola_descartados", marcha_outbox_dropped());
    if (!jb_end(&j)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return thingsboard_publish_attributes(buf);
}

static void on_mqtt_connected(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    s_attrs_pending = true;
    if (s_net_task != NULL) {
        xTaskNotifyGive(s_net_task);
    }
}

static void net_task(void *arg)
{
    static char buf[MARCHA_OUTBOX_MSG_MAX];   // Solo la usa esta tarea

    while (1) {
        if (!thingsboard_is_connected()) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
            continue;
        }
        if (s_attrs_pending) {
            if (publish_attributes() == ESP_OK) {
                s_attrs_pending = false;
            }
        }
        uint32_t id;
        bool urgent;
        if (!marcha_outbox_peek(buf, sizeof(buf), &id, &urgent)) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
            continue;
        }
        if (thingsboard_publish_telemetry(buf) == ESP_OK) {
            marcha_outbox_remove(id);
            if (urgent && s_mod.actuators && strstr(buf, "\"sos_evento\":\"inicio\"") != NULL) {
                actuators_play(&ACT_PATTERN_SOS_SENT);   // El paciente nota que el SOS ha salido
            }
            vTaskDelay(pdMS_TO_TICKS(NET_GAP_MS));
        } else {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}

/* ------------------------------------------------------------------ pantalla */

static void ui_set(int line, const char *text)
{
    char padded[17];
    snprintf(padded, sizeof(padded), "%-16.16s", text);
    if (strcmp(padded, s_ui_cache[line]) == 0) {
        return;
    }
    strlcpy(s_ui_cache[line], padded, sizeof(s_ui_cache[line]));
    oled_display_show_line(line, padded);
}

static void ui_gps(char *out, size_t len)
{
    if (!s_mod.gps) {
        snprintf(out, len, "GPS: no");
    } else if (!gps_is_powered()) {
        snprintf(out, len, "%s", (s_gps_probe_done && !s_gps_present) ? "GPS: sin datos" : "GPS: apagado");
    } else {
        nmea_fix_t fx = { 0 };
        if (gps_get_fix(&fx)) {
            snprintf(out, len, "GPS: OK %d sat", fx.satellites);
        } else {
            snprintf(out, len, "GPS: busca %d/%d", fx.sats_with_signal, fx.sats_in_view);
        }
    }
}

static void ui_status(char *out, size_t len, uint32_t t)
{
    out[0] = '\0';
    if (s_sos_active) {
        snprintf(out, len, "SOS! AUX=cancela");
    } else if (s_grip == GRIP_COUNTDOWN) {
        uint32_t elapsed = t - s_grip_t0;
        uint32_t left = (elapsed >= GRIP_COUNTDOWN_MS) ? 0 : (GRIP_COUNTDOWN_MS - elapsed + 999) / 1000;
        snprintf(out, len, "Agarre en %lu...", (unsigned long)left);
    } else if (s_grip == GRIP_MEASURE) {
        snprintf(out, len, "APRIETA FUERTE!");
    } else if (s_grip == GRIP_RESULT) {
        snprintf(out, len, "%s", s_grip_result);
    } else if (s_ui_msg[0] != '\0' && !reached(t, s_ui_msg_until)) {
        snprintf(out, len, "%s", s_ui_msg);
    } else if (s_sleep_in_s >= 0) {
        snprintf(out, len, "Dormir en %d s", s_sleep_in_s);
    } else {
        int pending = marcha_outbox_count();
        if (pending > 0 && !thingsboard_is_connected()) {
            snprintf(out, len, "Pendientes: %d", pending);
        }
    }
}

static void ui_update(uint32_t t)
{
    char l4[24], l5[24], l6[24], l7[24];
    uint32_t total;
    fsr_reading_t fr;
    bool fsr_ok;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    total = s_apoyos_total;
    fr = s_last_fsr;
    fsr_ok = s_last_fsr_ok;
    xSemaphoreGive(s_lock);

    ui_status(l7, sizeof(l7), t);
    char aviso[MARCHA_REMOTE_FILAS][17];
    const bool show_aviso = !aviso_blocked() && marcha_remote_get_text(aviso);

    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    if (s_portal_mode) {
        /* Las lineas 2-5 son del portal (red, clave e IP del Access Point) */
        snprintf(l6, sizeof(l6), "Apoyos: %lu", (unsigned long)total);
        ui_set(6, show_aviso ? aviso[0] : l6);
        ui_set(7, show_aviso ? aviso[1] : l7);
        xSemaphoreGive(s_ui_lock);
        return;
    }

    if (show_aviso) {
        for (int i = 0; i < MARCHA_REMOTE_FILAS; i++) {
            ui_set(4 + i, aviso[i]);
        }
        xSemaphoreGive(s_ui_lock);
        return;
    }

    if (s_ui_page == 0) {
        if (time_sync_is_valid()) {
            time_t now = time(NULL);
            struct tm lt;
            localtime_r(&now, &lt);
            strftime(l4, sizeof(l4), "%H:%M  %d/%m/%y", &lt);
        } else {
            snprintf(l4, sizeof(l4), "Hora: --:--");
        }
        snprintf(l5, sizeof(l5), "Apoyos: %lu", (unsigned long)total);
        if (s_sos_active) {
            ui_gps(l6, sizeof(l6));
        } else if (!s_mod.fsr) {
            snprintf(l6, sizeof(l6), "FSR: no");
        } else if (fsr_ok && fr.load_pct >= 0.0f) {
            snprintf(l6, sizeof(l6), "Carga: %3.0f %%", fr.load_pct);
        } else {
            snprintf(l6, sizeof(l6), "FSR sin calibrar");
        }
    } else {
        snprintf(l4, sizeof(l4), "IMU %s", s_mod.imu ? imu_chip_name() : "no");
        if (s_mod.fsr && fsr_is_calibrated()) {
            int z, f;
            fsr_get_calibration(&z, &f);
            snprintf(l5, sizeof(l5), "FSR %d-%dmV", z, f);
        } else {
            snprintf(l5, sizeof(l5), "%s", s_mod.fsr ? "FSR sin calibrar" : "FSR: no");
        }
        ui_gps(l6, sizeof(l6));
    }
    ui_set(4, l4);
    ui_set(5, l5);
    ui_set(6, l6);
    ui_set(7, l7);
    xSemaphoreGive(s_ui_lock);
}

/* ------------------------------------------------------------------ deep sleep */

#if CONFIG_MARCHA_DEEP_SLEEP_ENABLE
static bool sleep_blocked(void)
{
    return s_sos_active || s_grip != GRIP_IDLE || marcha_remote_busy() ||
           (s_mod.actuators && actuators_busy()) ||
           (s_mod.buttons && (buttons_is_pressed(BUTTON_SOS) || buttons_is_pressed(BUTTON_AUX))) ||
           uxQueueMessagesWaiting(s_events) > 0 ||
           (s_veto != NULL && s_veto());
}

static void resume_after_aborted_sleep(bool reinit_imu)
{
    if (reinit_imu && s_mod.imu) {
        imu_init();   // Vuelve a la configuracion normal de lectura
    }
    oled_display_power(true);
    s_paused = false;
    touch_activity();
}

static void enter_deep_sleep(void)
{
    ESP_LOGI(TAG, "%d s sin movimiento: preparando el deep sleep", CONFIG_MARCHA_SLEEP_IDLE_S);
    s_paused = true;
    vTaskDelay(pdMS_TO_TICKS(3 * CONFIG_MARCHA_SAMPLE_PERIOD_MS + 20));   // Termina la muestra en curso

    send_window(now_ms());
    stats_save();
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    ui_set(7, "Durmiendo...");
    xSemaphoreGive(s_ui_lock);

    /* Vaciar la cola si hay conexion (lo que no salga se queda en la memoria RTC) */
    uint32_t t0 = now_ms();
    while (marcha_outbox_count() > 0 && thingsboard_is_connected() &&
           !reached(now_ms(), t0 + CONFIG_MARCHA_SLEEP_FLUSH_TIMEOUT_S * 1000u)) {
        xTaskNotifyGive(s_net_task);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (thingsboard_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(500));   // Ultimos bytes por TLS
    }
    if (marcha_outbox_count() > 0) {
        ESP_LOGI(TAG, "Quedan %d mensajes en la cola: se enviaran al despertar", marcha_outbox_count());
    }

    if (sleep_blocked()) {
        ESP_LOGI(TAG, "Actividad durante la preparacion: no se duerme");
        resume_after_aborted_sleep(false);
        return;
    }
    if (s_mod.actuators) {
        actuators_stop();
    }
    if (s_mod.gps && gps_is_powered()) {
        gps_power(false);
    }

    /* Despertar por movimiento: INT1 debe quedar a 0 antes de dormir */
    if (imu_enable_wake_on_motion(CONFIG_MARCHA_WOM_THRESHOLD_MG) != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo activar el wake-on-motion: no se duerme");
        resume_after_aborted_sleep(true);
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    imu_clear_interrupt();
    vTaskDelay(pdMS_TO_TICKS(20));
    if (imu_int1_level() != 0 || sleep_blocked()) {
        ESP_LOGI(TAG, "Movimiento al ir a dormir: se cancela");
        resume_after_aborted_sleep(true);
        return;
    }

    oled_display_power(false);
    power_manager_set_timer_wakeup(marcha_remote_sleep_limit_s());
    power_manager_deep_sleep(true);   // No vuelve
}
#endif /* CONFIG_MARCHA_DEEP_SLEEP_ENABLE */

static void sleep_check(uint32_t t)
{
#if CONFIG_MARCHA_DEEP_SLEEP_ENABLE
    s_sleep_in_s = -1;
    if (!s_auto_sleep || !s_mod.imu) {
        return;   // Sin IMU no se podria despertar con el movimiento
    }
    if (sleep_blocked()) {
        s_last_activity_ms = t;
        return;
    }
    int32_t idle = (int32_t)(t - s_last_activity_ms);
    if (idle < 0) {
        idle = 0;   // Otra tarea acaba de apuntar actividad
    }
    const int32_t limit = CONFIG_MARCHA_SLEEP_IDLE_S * 1000;
    if (idle >= limit) {
        enter_deep_sleep();
    } else if (idle + SLEEP_WARN_S * 1000 >= limit) {
        s_sleep_in_s = (limit - idle + 999) / 1000;
    }
#else
    (void)t;
#endif
}

/* ------------------------------------------------------------------ control */

static void control_task(void *arg)
{
    uint32_t t = now_ms();
    uint32_t next_window = t + WINDOW_MS;
    uint32_t next_ui = t;
    unsigned windows = 0;

    while (1) {
        hub_event_t ev;
        if (xQueueReceive(s_events, &ev, pdMS_TO_TICKS(CONTROL_TICK_MS)) == pdTRUE) {
            handle_button(&ev, now_ms());
        }
        t = now_ms();
        gps_tick(t);
        sos_tick(t);
        grip_tick(t);
        aviso_tick(t);

        if (reached(t, next_window)) {
            send_window(t);
            next_window = t + WINDOW_MS;
            if (++windows % STATS_SAVE_WINDOWS == 0) {
                stats_save();
            }
        }
        if (reached(t, next_ui)) {
            ui_update(t);
            next_ui = t + UI_PERIOD_MS;
        }
        sleep_check(t);
    }
}

/* ------------------------------------------------------------------ API */

void sensor_hub_set_portal_mode(bool portal)
{
    if (s_ui_lock == NULL) {
        s_portal_mode = portal;
        return;
    }
    /* Con el mutex se garantiza que no queda ninguna escritura de la pantalla a medias */
    xSemaphoreTake(s_ui_lock, portMAX_DELAY);
    s_portal_mode = portal;
    xSemaphoreGive(s_ui_lock);
}

void sensor_hub_set_auto_sleep(bool enable, sensor_hub_sleep_veto_t veto)
{
    s_veto = veto;
    s_auto_sleep = enable;
    touch_activity();
    s_attrs_pending = true;
#if CONFIG_MARCHA_DEEP_SLEEP_ENABLE
    if (enable) {
        if (s_mod.imu) {
            ESP_LOGI(TAG, "Deep sleep tras %d s sin movimiento", CONFIG_MARCHA_SLEEP_IDLE_S);
        } else {
            ESP_LOGW(TAG, "Sin IMU no hay deep sleep (no se podria despertar con el movimiento)");
        }
    }
#endif
}

esp_err_t sensor_hub_start(void)
{
    if (s_lock != NULL) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    s_ui_lock = xSemaphoreCreateMutex();
    s_events = xQueueCreate(EVENT_QUEUE_LEN, sizeof(hub_event_t));
    ESP_RETURN_ON_FALSE(s_lock && s_ui_lock && s_events, ESP_ERR_NO_MEM, TAG, "sin memoria");
    ESP_RETURN_ON_ERROR(marcha_outbox_init(), TAG, "outbox");
    stats_load();

    s_boot_ms = now_ms();
    touch_activity();

    /* Botones primero: si se ha despertado con el SOS, el boton ya esta pulsado */
    s_mod.buttons   = ESP_ERROR_CHECK_WITHOUT_ABORT(buttons_init(on_button, NULL)) == ESP_OK;
    s_mod.actuators = ESP_ERROR_CHECK_WITHOUT_ABORT(actuators_init()) == ESP_OK;
    s_mod.imu       = ESP_ERROR_CHECK_WITHOUT_ABORT(imu_init()) == ESP_OK;
    s_mod.fsr       = ESP_ERROR_CHECK_WITHOUT_ABORT(fsr_init()) == ESP_OK;
    s_mod.gps       = ESP_ERROR_CHECK_WITHOUT_ABORT(gps_init()) == ESP_OK;   // Lo enciende ~5 s para comprobarlo

    ESP_LOGI(TAG, "Modulos: botones=%s actuadores=%s IMU=%s FSR=%s GPS=%s",
             s_mod.buttons ? "si" : "NO", s_mod.actuators ? "si" : "NO",
             s_mod.imu ? imu_chip_name() : "NO",
             s_mod.fsr ? (fsr_is_calibrated() ? "calibrado" : "SIN CALIBRAR") : "NO",
             s_mod.gps ? "si" : "NO");
    if (s_mod.fsr && !fsr_is_calibrated()) {
        ESP_LOGW(TAG, "FSR sin calibrar: los apoyos se detectan con el IMU y no se envia la carga. "
                      "Calibralo con el proyecto prueba_completa_sensores (paso 3)");
    }

    /* Avisos, alarmas y tests remotos: si fallan, el resto de la muleta sigue funcionando */
    if (ESP_ERROR_CHECK_WITHOUT_ABORT(marcha_remote_start()) == ESP_OK) {
        bool force = false;
#if CONFIG_MARCHA_TEST_FORCE_READY
        force = s_mod.fsr && fsr_is_calibrated() && CONFIG_MARCHA_FSR_FULL_SCALE_N > 0;
#endif
        marcha_remote_set_sensors(force, s_mod.imu || (s_mod.fsr && fsr_is_calibrated()));
    }

    gait_config_t gc = gait_default_config();
    gait_init(&s_gait, &gc, now_ms());

    ESP_RETURN_ON_ERROR(app_events_subscribe(APP_EVT_MQTT_CONNECTED, on_mqtt_connected, NULL), TAG, "eventos");
    esp_register_shutdown_handler(on_shutdown);

    ESP_RETURN_ON_FALSE(xTaskCreate(net_task, "tb_net", NET_STACK, NULL, NET_PRIO, &s_net_task) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "tarea net");
    ESP_RETURN_ON_FALSE(xTaskCreate(sampling_task, "sampling", SAMPLING_STACK, NULL, SAMPLING_PRIO, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "tarea sampling");
    ESP_RETURN_ON_FALSE(xTaskCreate(control_task, "control", CONTROL_STACK, NULL, CONTROL_PRIO, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "tarea control");

    if (s_mod.actuators && power_manager_boot_cause() == POWER_BOOT_POWER_ON) {
        actuators_play(&ACT_PATTERN_OK);   // Pitido de encendido (no en cada despertar)
    }
    return ESP_OK;
}
