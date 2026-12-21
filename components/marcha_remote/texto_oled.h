#pragma once

#define COLUMNAS_OLED 16

// Rellena una fila con caracteres seguros para la fuente ASCII de la SSD1306.
const char *preparar_fila_oled(const char *texto, char fila[COLUMNAS_OLED + 1]);
