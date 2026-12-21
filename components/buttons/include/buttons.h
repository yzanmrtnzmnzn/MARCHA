#pragma once
/*
 * Pulsadores SOS (GPIO33) y AUX (GPIO32), activos a nivel bajo.
 * Interrupcion por flanco + tarea con antirrebote. Eventos:
 *   PRESS  -> al confirmar la pulsacion (tras el antirrebote)
 *   LONG   -> al alcanzar el tiempo de pulsacion larga SIN soltar (SOS: 1 s, AUX: 3 s)
 *   SHORT  -> al soltar antes de la pulsacion larga
 * El callback se ejecuta en la tarea de botones: no bloquearlo.
 */
#include <stdbool.h>
#include "esp_err.h"

typedef enum {
    BUTTON_SOS = 0,
    BUTTON_AUX,
    BUTTON_COUNT,
} button_id_t;

typedef enum {
    BUTTON_EVT_PRESS = 0,
    BUTTON_EVT_SHORT,
    BUTTON_EVT_LONG,
} button_evt_t;

typedef void (*button_cb_t)(button_id_t id, button_evt_t evt, void *arg);

esp_err_t buttons_init(button_cb_t cb, void *arg);

/* Cambia el callback (p. ej. al pasar de las pruebas al firmware normal). */
void buttons_set_callback(button_cb_t cb, void *arg);

bool buttons_is_pressed(button_id_t id);

const char *buttons_name(button_id_t id);
const char *buttons_evt_name(button_evt_t evt);
