/*
 * Pruebas en el PC del algoritmo de marcha (components/gait), con senales sinteticas.
 *   cd test/host && make
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "gait.h"

static int s_fail = 0, s_total = 0;

#define CHECK(cond, ...) do { \
    s_total++; \
    if (cond) { printf("  ok    "); } else { printf("  FALLO "); s_fail++; } \
    printf(__VA_ARGS__); printf("\n"); \
} while (0)

#define NEAR(a, b, tol) (fabs((double)(a) - (double)(b)) <= (tol))

#define DT_MS 20   /* 50 Hz, como el firmware */

/* --- Generadores de senal --- */

/* FSR: apoyos de 400 ms con carga 'peak' cada 'period_ms', desde t0 durante n apoyos */
static float fsr_signal(uint32_t t, uint32_t t0, uint32_t period_ms, int n, float peak)
{
    if (t < t0) return 0.0f;
    uint32_t k = (t - t0) / period_ms;
    if ((int)k >= n) return 0.0f;
    uint32_t ph = (t - t0) % period_ms;
    if (ph < 400) {
        /* Triangulo: sube y baja */
        float x = ph < 200 ? ph / 200.0f : (400 - ph) / 200.0f;
        return peak * x;
    }
    return 0.0f;
}

static void feed(gait_state_t *g, uint32_t *t, uint32_t until, float (*load)(uint32_t), float (*acc)(uint32_t),
                 int *apoyos_seen)
{
    for (; *t < until; *t += DT_MS) {
        gait_input_t in = {
            .t_ms = *t,
            .has_imu = acc != NULL,
            .acc_mag_g = acc ? acc(*t) : 0.0f,
            .load_pct = load ? load(*t) : -1.0f,
        };
        if (gait_update(g, &in) && apoyos_seen) {
            (*apoyos_seen)++;
        }
    }
}

/* Escenario 1: 20 apoyos a 1 Hz, pausa, 10 apoyos a 1 Hz (FSR calibrado) */
static float load_s1(uint32_t t)
{
    return fsr_signal(t, 1000, 1000, 20, 60.0f) + fsr_signal(t, 26000, 1000, 10, 80.0f);
}
static float acc_still(uint32_t t) { (void)t; return 1.0f; }

static void test_fsr_walk(void)
{
    printf("\n[1] FSR calibrado: 20 apoyos, parada de 5 s, 10 apoyos\n");
    gait_config_t cfg = gait_default_config();
    gait_state_t g;
    gait_init(&g, &cfg, 0);
    uint32_t t = 0;
    int seen = 0;
    feed(&g, &t, 40000, load_s1, acc_still, &seen);   // Termina con la segunda parada ya cerrada
    gait_window_t w;
    gait_take_window(&g, t, &w);
    CHECK(w.apoyos == 30, "apoyos = %u (esperado 30)", (unsigned)w.apoyos);
    CHECK(seen == 30, "gait_update devolvio true %d veces (esperado 30)", seen);
    CHECK(w.apoyos_marcha == 30, "apoyos_marcha = %u (esperado 30)", (unsigned)w.apoyos_marcha);
    CHECK(w.paradas == 2, "paradas = %u (esperado 2)", (unsigned)w.paradas);
    CHECK(NEAR(w.t_marcha_s, 28.0, 0.2), "t_marcha_s = %.2f (esperado 28)", w.t_marcha_s);
    CHECK(NEAR(w.tramo_max_s, 19.0, 0.2), "tramo_max_s = %.2f (esperado 19)", w.tramo_max_s);
    CHECK(NEAR(w.cadencia_apm, 60.0, 0.5), "cadencia_apm = %.2f (esperado 60)", w.cadencia_apm);
    CHECK(NEAR(w.intervalo_ms, 1000.0, 5.0), "intervalo_ms = %.1f (esperado 1000)", w.intervalo_ms);
    CHECK(w.variab_pct >= 0.0f && w.variab_pct < 1.0f, "variab_pct = %.2f (esperado ~0)", w.variab_pct);
    CHECK(w.n_cargas == 30, "n_cargas = %u (esperado 30)", (unsigned)w.n_cargas);
    double esperado = (20 * 60.0 + 10 * 80.0) / 30.0;
    CHECK(NEAR(w.carga_media_pct, esperado, 2.0), "carga_media_pct = %.1f (esperado %.1f)", w.carga_media_pct, esperado);
    CHECK(NEAR(w.carga_max_pct, 80.0, 2.0), "carga_max_pct = %.1f (esperado 80)", w.carga_max_pct);
    CHECK(!gait_is_moving(&g), "sin movimiento del IMU -> moving = false");
}

/* Escenario 2: IMU sin FSR, golpes de 0,8 g cada 800 ms */
static float acc_s2(uint32_t t)
{
    if (t >= 2000 && t < 2000 + 15 * 800 && ((t - 2000) % 800) < 40) {
        return 1.8f;
    }
    return 1.0f;
}

static void test_imu_walk(void)
{
    printf("\n[2] Solo IMU: 15 golpes cada 800 ms\n");
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    feed(&g, &t, 20000, NULL, acc_s2, NULL);
    gait_window_t w;
    gait_take_window(&g, t, &w);
    CHECK(w.apoyos == 15, "apoyos = %u (esperado 15)", (unsigned)w.apoyos);
    CHECK(w.apoyos_marcha == 15, "apoyos_marcha = %u (esperado 15)", (unsigned)w.apoyos_marcha);
    CHECK(NEAR(w.cadencia_apm, 75.0, 1.0), "cadencia_apm = %.2f (esperado 75)", w.cadencia_apm);
    CHECK(w.paradas == 1, "paradas = %u (esperado 1)", (unsigned)w.paradas);
    CHECK(w.carga_media_pct < 0.0f && w.n_cargas == 0, "sin FSR: carga_media_pct < 0 (%.1f)", w.carga_media_pct);
    CHECK(w.activo_s > 0.0f, "activo_s = %.2f (> 0)", w.activo_s);
}

/* Escenario 3: rebote del FSR (dos subidas a 100 ms) cuenta como un apoyo */
static float load_s3(uint32_t t)
{
    if (t >= 1000 && t < 1100) return 50.0f;
    if (t >= 1100 && t < 1160) return 5.0f;
    if (t >= 1160 && t < 1400) return 55.0f;
    return 0.0f;
}

static void test_bounce(void)
{
    printf("\n[3] Rebote del FSR\n");
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    feed(&g, &t, 3000, load_s3, NULL, NULL);
    gait_window_t w;
    gait_take_window(&g, t, &w);
    CHECK(w.apoyos == 1, "apoyos = %u (esperado 1)", (unsigned)w.apoyos);
    CHECK(w.apoyos_marcha == 0, "un apoyo suelto no es marcha (%u)", (unsigned)w.apoyos_marcha);
}

/* Escenario 4: apoyos sueltos cada 3 s (no es marcha) */
static float load_s4(uint32_t t) { return fsr_signal(t, 500, 3000, 6, 40.0f); }

static void test_isolated(void)
{
    printf("\n[4] Apoyos sueltos cada 3 s\n");
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    feed(&g, &t, 20000, load_s4, acc_still, NULL);
    gait_window_t w;
    gait_take_window(&g, t, &w);
    CHECK(w.apoyos == 6, "apoyos = %u (esperado 6)", (unsigned)w.apoyos);
    CHECK(w.apoyos_marcha == 0, "apoyos_marcha = %u (esperado 0)", (unsigned)w.apoyos_marcha);
    CHECK(w.paradas == 0, "paradas = %u (esperado 0)", (unsigned)w.paradas);
    CHECK(w.cadencia_apm < 0.0f, "sin marcha: cadencia < 0 (%.1f)", w.cadencia_apm);
}

/* Escenario 5: cortar ventanas a mitad de la marcha no pierde ni duplica nada */
static float load_s5(uint32_t t) { return fsr_signal(t, 1000, 900, 40, 50.0f); }

static void test_windows(void)
{
    printf("\n[5] Ventanas de 7 s durante 40 apoyos\n");
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    uint32_t apoyos = 0, marcha = 0, paradas = 0, n_int = 0;
    double t_marcha = 0.0;
    while (t < 45000) {
        uint32_t until = t + 7000;
        feed(&g, &t, until, load_s5, acc_still, NULL);
        gait_window_t w;
        gait_take_window(&g, t, &w);
        apoyos += w.apoyos;
        marcha += w.apoyos_marcha;
        paradas += w.paradas;
        n_int += w.n_intervalos;
        t_marcha += w.t_marcha_s;
    }
    CHECK(apoyos == 40, "suma apoyos = %u (esperado 40)", (unsigned)apoyos);
    CHECK(marcha == 40, "suma apoyos_marcha = %u (esperado 40)", (unsigned)marcha);
    CHECK(n_int == 39, "suma intervalos = %u (esperado 39)", (unsigned)n_int);
    CHECK(NEAR(t_marcha, 39 * 0.9, 0.2), "suma t_marcha = %.2f (esperado %.2f)", t_marcha, 39 * 0.9);
    CHECK(paradas == 1, "suma paradas = %u (esperado 1)", (unsigned)paradas);
}

/* Escenario 6: variabilidad con intervalos alternos 800/1200 ms */
static uint32_t s_beats[32];
static int s_nbeats = 0;
static float load_s6(uint32_t t)
{
    for (int i = 0; i < s_nbeats; i++) {
        if (t >= s_beats[i] && t < s_beats[i] + 300) return 60.0f;
    }
    return 0.0f;
}

static void test_variability(void)
{
    printf("\n[6] Variabilidad: intervalos alternos de 800 y 1200 ms\n");
    uint32_t tb = 1000;
    s_nbeats = 21;
    for (int i = 0; i < s_nbeats; i++) {
        s_beats[i] = tb;
        tb += (i % 2 == 0) ? 800 : 1200;
    }
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    feed(&g, &t, tb + 500, load_s6, acc_still, NULL);
    gait_window_t w;
    gait_take_window(&g, t, &w);
    /* 20 intervalos alternos: media 1000, desviacion tipica muestral = 200*sqrt(20/19) */
    double cv = 100.0 * 200.0 * sqrt(20.0 / 19.0) / 1000.0;
    CHECK(w.n_intervalos == 20, "intervalos = %u (esperado 20)", (unsigned)w.n_intervalos);
    CHECK(NEAR(w.intervalo_ms, 1000.0, 10.0), "intervalo_ms = %.1f (esperado 1000)", w.intervalo_ms);
    CHECK(NEAR(w.variab_pct, cv, 1.0), "variab_pct = %.2f (esperado %.2f)", w.variab_pct, cv);
}

/* Escenario 7: deteccion de movimiento */
static float acc_noise(uint32_t t) { return 1.0f + 0.15f * sinf((float)t * 0.03f); }

static void test_activity(void)
{
    printf("\n[7] Deteccion de movimiento\n");
    gait_state_t g;
    gait_init(&g, NULL, 0);
    uint32_t t = 0;
    feed(&g, &t, 3000, NULL, acc_still, NULL);
    CHECK(!gait_is_moving(&g), "quieta -> no hay movimiento");
    feed(&g, &t, 6000, NULL, acc_noise, NULL);
    CHECK(gait_is_moving(&g), "balanceo de 0,15 g -> hay movimiento");
    feed(&g, &t, 9000, NULL, acc_still, NULL);
    CHECK(!gait_is_moving(&g), "vuelve a estar quieta -> no hay movimiento");
}

int main(void)
{
    printf("Pruebas del algoritmo de marcha (gait)\n");
    test_fsr_walk();
    test_imu_walk();
    test_bounce();
    test_isolated();
    test_windows();
    test_variability();
    test_activity();
    printf("\n%d/%d comprobaciones correctas\n", s_total - s_fail, s_total);
    return s_fail == 0 ? 0 : 1;
}
