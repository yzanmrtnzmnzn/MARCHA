#pragma once
/*
 * Zumbador (GPIO19) y motor de vibracion (GPIO18), ambos a traves de un BC337
 * (nivel alto = encendido). Los avisos son patrones que ejecuta una tarea propia:
 * las funciones vuelven al momento y nunca bloquean a quien las llama.
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint8_t  repeat;    // Numero de pulsos
    uint16_t on_ms;     // Duracion de cada pulso
    uint16_t off_ms;    // Pausa entre pulsos
    bool     buzzer;
    bool     motor;
} act_pattern_t;

/* Avisos predefinidos */
extern const act_pattern_t ACT_PATTERN_OK;          // 1 pitido corto
extern const act_pattern_t ACT_PATTERN_CANCEL;      // 1 pitido largo
extern const act_pattern_t ACT_PATTERN_SOS;         // 3 pitidos + 3 vibraciones
extern const act_pattern_t ACT_PATTERN_SOS_SENT;    // 1 vibracion: el SOS ha llegado a ThingsBoard
extern const act_pattern_t ACT_PATTERN_ATTENTION;   // 2 pitidos cortos
extern const act_pattern_t ACT_PATTERN_ERROR;       // 4 pitidos rapidos

esp_err_t actuators_init(void);
bool      actuators_is_ready(void);

/* Encola un patron (se copia). Si la cola esta llena se descarta y devuelve ESP_ERR_TIMEOUT. */
esp_err_t actuators_play(const act_pattern_t *pattern);

/* Corta el patron en curso y vacia la cola. */
void actuators_stop(void);

/* true mientras suena o vibra algo. */
bool actuators_busy(void);
