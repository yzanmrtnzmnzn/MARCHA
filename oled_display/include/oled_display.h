#pragma once
#include <stdbool.h>
#include "esp_err.h"

/* Requiere el bus I2C compartido ya creado (i2c_bus_init). ESP_ERR_NOT_FOUND si no hay pantalla. */
esp_err_t oled_display_init(void);

void oled_display_show_line(int line, const char *text);

/* Enciende o apaga el panel (se apaga antes del deep sleep). */
void oled_display_power(bool on);
