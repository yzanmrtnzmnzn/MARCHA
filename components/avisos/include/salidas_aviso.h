#pragma once
/*
 * Salidas que pide el aviso activo. avisos.c las ajusta y sensor_hub las lleva al componente
 * actuators (unico dueno de los GPIO del zumbador y del motor), donde el SOS tiene prioridad.
 * Las salidas son todo/nada: 0 apaga y de 1 a 100 enciende.
 */
#include <stdbool.h>
#include <stdint.h>

void ajustar_zumbador(uint8_t porcentaje);
void ajustar_vibrador(uint8_t porcentaje);

bool aviso_pide_zumbador(void);
bool aviso_pide_vibrador(void);
