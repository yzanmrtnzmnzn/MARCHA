#pragma once
/*
 * Algoritmo de marcha con muleta, SIN dependencias de hardware (se prueba en el PC: test/host).
 *
 * Un "apoyo" es cada vez que el paciente carga peso en la muleta. Se detecta:
 *   - Con el FSR CALIBRADO: flanco de subida de la carga (load_on_pct) con histeresis (load_off_pct).
 *     Ademas se guarda la carga maxima de cada apoyo.
 *   - Sin FSR calibrado: pico de aceleracion dinamica del IMU (golpe de la muleta contra el suelo).
 * Dos apoyos a menos de min_interval_ms cuentan como uno (rebotes).
 *
 * Un "tramo de marcha" son min_bout_apoyos o mas apoyos seguidos, cada uno a menos de max_gap_ms
 * del anterior. Cuando un tramo de marcha se corta (hueco > max_gap_ms) cuenta como una "parada".
 * El tiempo caminando es la suma de los intervalos entre apoyos dentro de tramos de marcha.
 *
 * Las metricas se acumulan por "ventanas": gait_take_window() devuelve lo ocurrido desde la
 * ventana anterior y empieza otra (el tramo en curso continua en la ventana siguiente).
 */
#include <stdbool.h>
#include <stdint.h>

#define GAIT_MAX_BOUT_APOYOS 8   // Tope de min_bout_apoyos

typedef struct {
    float    impact_thr_g;      // IMU: aceleracion dinamica minima para contar un apoyo
    float    load_on_pct;       // FSR: carga para dar el apoyo por empezado
    float    load_off_pct;      // FSR: carga por debajo de la cual el apoyo termina
    uint32_t min_interval_ms;   // Apoyos mas juntos = el mismo apoyo
    uint32_t max_gap_ms;        // Hueco mayor = parada (fin del tramo)
    uint16_t min_bout_apoyos;   // Apoyos seguidos para considerar que esta caminando
    float    activity_thr_g;    // Media de |aceleracion dinamica| por encima = hay movimiento
} gait_config_t;

typedef struct {
    uint32_t t_ms;        // Tiempo monotono en ms
    bool     has_imu;     // acc_mag_g es valida
    float    acc_mag_g;   // Modulo de la aceleracion (~1 g en reposo)
    float    load_pct;    // Carga del FSR calibrado (0-100). < 0 = sin FSR calibrado
} gait_input_t;

typedef struct {
    uint32_t window_ms;         // Duracion de la ventana
    uint32_t apoyos;            // Todos los apoyos detectados
    uint32_t apoyos_marcha;     // Apoyos dentro de tramos de marcha
    float    t_marcha_s;        // Tiempo caminando
    uint32_t paradas;           // Tramos de marcha que han terminado
    float    tramo_max_s;       // Tramo de marcha continuo mas largo (desde su inicio)
    uint32_t n_intervalos;      // Intervalos entre apoyos usados en las medias
    float    intervalo_ms;      // Intervalo medio entre apoyos (< 0 si no hay)
    float    cadencia_apm;      // Apoyos por minuto caminando (< 0 si no hay)
    float    variab_pct;        // Coeficiente de variacion del intervalo, % (< 0 si < 2 intervalos)
    uint32_t n_cargas;          // Apoyos con carga medida (FSR calibrado)
    float    carga_media_pct;   // Media de la carga maxima de cada apoyo (< 0 si no hay)
    float    carga_max_pct;     // Mayor carga de la ventana (< 0 si no hay)
    float    activo_s;          // Tiempo con movimiento segun el IMU
} gait_window_t;

typedef struct {
    gait_config_t cfg;

    /* Senal del IMU */
    bool     grav_ready;
    float    grav_g;            // Media lenta del modulo (gravedad)
    float    activity_g;        // Media rapida de |aceleracion dinamica|
    bool     impact_armed;
    bool     moving;

    /* FSR */
    bool     load_high;
    bool     load_counted;      // El apoyo en curso se ha contado
    float    load_peak;

    /* Apoyos y tramos */
    bool     have_last;
    uint32_t last_apoyo_ms;
    uint16_t bout_count;
    uint32_t bout_start_ms;
    bool     bout_walking;
    uint8_t  n_pending;
    uint32_t pending_ms[GAIT_MAX_BOUT_APOYOS];

    /* Ventana en curso */
    bool     have_t;
    uint32_t last_t_ms;
    uint32_t win_start_ms;
    uint32_t w_apoyos;
    uint32_t w_apoyos_marcha;
    uint32_t w_paradas;
    double   w_int_sum;
    double   w_int_sumsq;
    uint32_t w_int_n;
    uint32_t w_tramo_max_ms;
    double   w_load_sum;
    uint32_t w_load_n;
    float    w_load_max;
    uint32_t w_active_ms;
} gait_state_t;

gait_config_t gait_default_config(void);

void gait_init(gait_state_t *g, const gait_config_t *cfg, uint32_t t_ms);

/* Procesa una muestra. Devuelve true si en ella se ha detectado un apoyo nuevo. */
bool gait_update(gait_state_t *g, const gait_input_t *in);

/* true si el IMU indica movimiento ahora mismo. */
bool gait_is_moving(const gait_state_t *g);

/* true si hay un tramo de marcha en curso. */
bool gait_is_walking(const gait_state_t *g);

/* Devuelve las metricas desde la ventana anterior y empieza una nueva. */
void gait_take_window(gait_state_t *g, uint32_t t_ms, gait_window_t *out);
