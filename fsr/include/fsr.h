#pragma once
/*
 * FSR402 en la empunadura, leido por ADC1 (GPIO36) con calibracion de eFuse.
 * La calibracion del paciente (0 % y 100 %) se guarda en NVS (namespace "fsr").
 * Requiere NVS inicializado antes (config_store_init()).
 */
#include <stdbool.h>
#include "esp_err.h"
#include "fsr_calc.h"

typedef struct {
    int   mv;          // Tension en el nodo del divisor
    float ohm;         // Resistencia estimada del FSR (-1 = sin apoyo/abierto)
    float load_pct;    // Carga relativa calibrada (-1 = sin calibrar)
} fsr_reading_t;

esp_err_t fsr_init(void);
bool      fsr_is_ready(void);

/* Media de varias muestras del ADC, en mV. */
esp_err_t fsr_read_mv(int *out_mv);

/* Lectura completa (mV, ohmios y % de carga). */
esp_err_t fsr_read(fsr_reading_t *out);

/* Calibracion: guarda la lectura actual como 0 % (muleta sin apoyar) o 100 % (apoyo maximo). */
esp_err_t fsr_calibrate_zero(void);
esp_err_t fsr_calibrate_full(void);
void      fsr_get_calibration(int *zero_mv, int *full_mv);
bool      fsr_is_calibrated(void);
