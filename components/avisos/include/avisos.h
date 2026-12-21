#pragma once

#include <stdint.h>
#include "tb_control.h"

void iniciar_avisos(void (*mostrar_texto)(const char *));
void aplicar_orden(const orden_tb_t *orden);
// Cero indica que no hay aviso local. Es independiente del identificador SOS.
uint32_t aviso_actual(void);
void detener_aviso(void);

// Avisos temporizados: parar actuadores sin borrar el texto del aviso.
bool iniciar_aviso_temporal(const char *texto, bool sonido, int64_t ahora_ms);
void actualizar_aviso_temporal(int64_t ahora_ms);

// Durante un SOS, la prueba de agarre o un test no empiezan avisos temporizados nuevos.
void avisos_bloquear(bool bloqueado);
bool avisos_disponibles(void);
// Apaga zumbador y motor pero deja el texto hasta que se confirme con AUX.
void silenciar_aviso(void);
