#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
esp_err_t marcha_tests_init(void);
bool marcha_tests_rpc(const char *json,size_t len,const char *topic);
void marcha_tests_sample(int64_t now,float force,uint32_t steps);
void marcha_tests_tick(int64_t now);
/* Sensores que de verdad responden (se combinan con las opciones de menuconfig). */
void marcha_tests_set_sensors(bool force,bool motion);
bool marcha_tests_active(void);
/* Test en curso, resultado por publicar u orden sin procesar: la muleta no debe dormirse. */
bool marcha_tests_busy(void);
