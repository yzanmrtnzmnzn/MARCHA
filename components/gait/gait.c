#include "gait.h"
#include <math.h>
#include <string.h>

/* Filtros: a 50 Hz, ALPHA_GRAV ~ 1 s de constante de tiempo y ALPHA_ACT ~ 0,2 s */
#define ALPHA_GRAV 0.02f
#define ALPHA_ACT  0.10f

gait_config_t gait_default_config(void)
{
    /* Valores de partida: hay que ajustarlos caminando con la muleta */
    gait_config_t c = {
        .impact_thr_g    = 0.35f,
        .load_on_pct     = 25.0f,
        .load_off_pct    = 12.0f,
        .min_interval_ms = 300,
        .max_gap_ms      = 2500,
        .min_bout_apoyos = 3,
        .activity_thr_g  = 0.03f,
    };
    return c;
}

void gait_init(gait_state_t *g, const gait_config_t *cfg, uint32_t t_ms)
{
    memset(g, 0, sizeof(*g));
    g->cfg = cfg ? *cfg : gait_default_config();
    if (g->cfg.min_bout_apoyos < 1) {
        g->cfg.min_bout_apoyos = 1;
    } else if (g->cfg.min_bout_apoyos > GAIT_MAX_BOUT_APOYOS) {
        g->cfg.min_bout_apoyos = GAIT_MAX_BOUT_APOYOS;
    }
    g->impact_armed = true;
    g->win_start_ms = t_ms;
    g->last_t_ms = t_ms;
    g->have_t = true;
    g->w_load_max = -1.0f;
}

static void commit_interval(gait_state_t *g, uint32_t interval_ms)
{
    g->w_int_sum += interval_ms;
    g->w_int_sumsq += (double)interval_ms * (double)interval_ms;
    g->w_int_n++;
}

static void close_bout(gait_state_t *g)
{
    if (g->bout_walking) {
        g->w_paradas++;
    }
    g->bout_count = 0;
    g->bout_walking = false;
    g->n_pending = 0;
}

static void register_apoyo(gait_state_t *g, uint32_t t)
{
    g->w_apoyos++;

    if (g->bout_count > 0 && g->have_last && (uint32_t)(t - g->last_apoyo_ms) <= g->cfg.max_gap_ms) {
        uint32_t interval = t - g->last_apoyo_ms;
        g->bout_count++;
        if (g->bout_walking) {
            commit_interval(g, interval);
            g->w_apoyos_marcha++;
        } else {
            if (g->n_pending < GAIT_MAX_BOUT_APOYOS) {
                g->pending_ms[g->n_pending++] = interval;
            }
            if (g->bout_count >= g->cfg.min_bout_apoyos) {
                /* El tramo ya es marcha: cuentan tambien sus primeros apoyos */
                g->bout_walking = true;
                for (uint8_t i = 0; i < g->n_pending; i++) {
                    commit_interval(g, g->pending_ms[i]);
                }
                g->n_pending = 0;
                g->w_apoyos_marcha += g->bout_count;
            }
        }
    } else {
        if (g->bout_count > 0) {
            close_bout(g);
        }
        g->bout_count = 1;
        g->bout_start_ms = t;
        g->n_pending = 0;
        g->bout_walking = (g->cfg.min_bout_apoyos <= 1);
        if (g->bout_walking) {
            g->w_apoyos_marcha++;
        }
    }

    if (g->bout_walking) {
        uint32_t dur = t - g->bout_start_ms;
        if (dur > g->w_tramo_max_ms) {
            g->w_tramo_max_ms = dur;
        }
    }
    g->last_apoyo_ms = t;
    g->have_last = true;
}

/* Devuelve true si se puede contar un apoyo en t (no es un rebote del anterior) */
static bool apoyo_allowed(const gait_state_t *g, uint32_t t)
{
    return !g->have_last || (uint32_t)(t - g->last_apoyo_ms) >= g->cfg.min_interval_ms;
}

static void record_load(gait_state_t *g, float peak)
{
    g->w_load_sum += peak;
    g->w_load_n++;
    if (peak > g->w_load_max) {
        g->w_load_max = peak;
    }
}

bool gait_update(gait_state_t *g, const gait_input_t *in)
{
    const uint32_t t = in->t_ms;
    bool apoyo = false;

    /* Tiempo transcurrido desde la muestra anterior (para el tiempo activo) */
    uint32_t dt = g->have_t ? (uint32_t)(t - g->last_t_ms) : 0;
    if (dt > 1000) {
        dt = 0;   // Hueco anomalo (pausa del muestreo): no se cuenta
    }
    g->last_t_ms = t;
    g->have_t = true;

    /* ---- IMU: gravedad, actividad e impactos ---- */
    float dyn = 0.0f;
    if (in->has_imu) {
        if (!g->grav_ready) {
            g->grav_g = in->acc_mag_g;
            g->grav_ready = true;
        }
        dyn = in->acc_mag_g - g->grav_g;
        g->grav_g += ALPHA_GRAV * (in->acc_mag_g - g->grav_g);
        g->activity_g += ALPHA_ACT * (fabsf(dyn) - g->activity_g);
        g->moving = g->activity_g > g->cfg.activity_thr_g;
        if (g->moving) {
            g->w_active_ms += dt;
        }
    } else {
        g->moving = false;
    }

    /* ---- Deteccion de apoyos ---- */
    if (in->load_pct >= 0.0f) {
        /* FSR calibrado: flancos de la carga con histeresis */
        if (!g->load_high && in->load_pct >= g->cfg.load_on_pct) {
            g->load_high = true;
            g->load_peak = in->load_pct;
            g->load_counted = apoyo_allowed(g, t);
            if (g->load_counted) {
                register_apoyo(g, t);
                apoyo = true;
            }
        } else if (g->load_high) {
            if (in->load_pct > g->load_peak) {
                g->load_peak = in->load_pct;
            }
            if (in->load_pct <= g->cfg.load_off_pct) {
                g->load_high = false;
                if (g->load_counted) {
                    record_load(g, g->load_peak);
                }
            }
        }
    } else if (in->has_imu) {
        /* Sin FSR: picos de aceleracion dinamica (golpe de la muleta) */
        if (g->load_high) {
            g->load_high = false;   // Por si el FSR deja de estar disponible a mitad de un apoyo
        }
        if (g->impact_armed && dyn >= g->cfg.impact_thr_g) {
            g->impact_armed = false;
            if (apoyo_allowed(g, t)) {
                register_apoyo(g, t);
                apoyo = true;
            }
        } else if (!g->impact_armed && dyn < 0.5f * g->cfg.impact_thr_g) {
            g->impact_armed = true;
        }
    }

    /* ---- Fin de tramo por hueco largo ---- */
    if (g->bout_count > 0 && (uint32_t)(t - g->last_apoyo_ms) > g->cfg.max_gap_ms) {
        close_bout(g);
    }
    return apoyo;
}

bool gait_is_moving(const gait_state_t *g)
{
    return g->moving;
}

bool gait_is_walking(const gait_state_t *g)
{
    return g->bout_walking;
}

void gait_take_window(gait_state_t *g, uint32_t t_ms, gait_window_t *out)
{
    memset(out, 0, sizeof(*out));
    out->window_ms = t_ms - g->win_start_ms;
    out->apoyos = g->w_apoyos;
    out->apoyos_marcha = g->w_apoyos_marcha;
    out->t_marcha_s = (float)(g->w_int_sum / 1000.0);
    out->paradas = g->w_paradas;
    out->tramo_max_s = g->w_tramo_max_ms / 1000.0f;
    out->n_intervalos = g->w_int_n;
    out->activo_s = g->w_active_ms / 1000.0f;

    if (g->w_int_n > 0) {
        double mean = g->w_int_sum / g->w_int_n;
        out->intervalo_ms = (float)mean;
        out->cadencia_apm = (mean > 0.0) ? (float)(60000.0 / mean) : -1.0f;
        if (g->w_int_n >= 2 && mean > 0.0) {
            double var = (g->w_int_sumsq - g->w_int_n * mean * mean) / (g->w_int_n - 1);
            if (var < 0.0) {
                var = 0.0;   // Redondeo
            }
            out->variab_pct = (float)(100.0 * sqrt(var) / mean);
        } else {
            out->variab_pct = -1.0f;
        }
    } else {
        out->intervalo_ms = -1.0f;
        out->cadencia_apm = -1.0f;
        out->variab_pct = -1.0f;
    }

    out->n_cargas = g->w_load_n;
    if (g->w_load_n > 0) {
        out->carga_media_pct = (float)(g->w_load_sum / g->w_load_n);
        out->carga_max_pct = g->w_load_max;
    } else {
        out->carga_media_pct = -1.0f;
        out->carga_max_pct = -1.0f;
    }

    /* Nueva ventana: el estado del tramo en curso se conserva */
    g->win_start_ms = t_ms;
    g->w_apoyos = 0;
    g->w_apoyos_marcha = 0;
    g->w_paradas = 0;
    g->w_int_sum = 0.0;
    g->w_int_sumsq = 0.0;
    g->w_int_n = 0;
    g->w_tramo_max_ms = 0;
    g->w_load_sum = 0.0;
    g->w_load_n = 0;
    g->w_load_max = -1.0f;
    g->w_active_ms = 0;
}
