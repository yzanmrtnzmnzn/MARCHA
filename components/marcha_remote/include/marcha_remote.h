#pragma once
/*
 * Control remoto de la muleta desde ThingsBoard (RPC y atributos compartidos):
 *   avisos            aviso, parar_aviso, marcha_signal; intensidad_*, texto_oled
 *   alarmas           marcha_alarm_list / upsert / delete (guardadas en NVS)
 *   tests remotos     marcha_test_status / start / result / finish / cancel
 *
 * Todo se ejecuta en una tarea propia de baja prioridad: escribir en NVS o esperar a la red no
 * retrasa ni el muestreo ni el SOS. sensor_hub solo consulta el estado con estas funciones, que
 * no bloquean y son seguras desde cualquier tarea.
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define MARCHA_REMOTE_FILAS 4

/* Crea la tarea y se registra en el cliente de ThingsBoard. Requiere NVS iniciado. */
esp_err_t marcha_remote_start(void);

/* Sensores disponibles para los tests remotos. */
void marcha_remote_set_sensors(bool force, bool motion);

/* Una muestra para el test en curso (se ignora si no hay ninguno). force_n = NAN sin dato. */
void marcha_remote_sample(float force_n, uint32_t apoyos);

/* true mientras hay un SOS o una prueba de agarre: no empiezan senales ni alarmas. */
void marcha_remote_set_blocked(bool blocked);

/* Identificador del aviso activo (0 = ninguno). */
uint32_t marcha_remote_aviso_id(void);

/* El paciente confirma el aviso 'id' con AUX. */
void marcha_remote_confirm(uint32_t id);

/* Texto del aviso en filas de 16 caracteres. false si no hay texto que mostrar. */
bool marcha_remote_get_text(char filas[MARCHA_REMOTE_FILAS][17]);

/* Salidas que pide el aviso activo. */
void marcha_remote_get_outputs(bool *zumbador, bool *motor);

/* true si no conviene dormir: aviso reciente, test en curso, orden pendiente o alarma cercana. */
bool marcha_remote_busy(void);

/* Segundos que se puede dormir antes de la proxima alarma (0 = no hay ninguna programada). */
uint32_t marcha_remote_sleep_limit_s(void);
