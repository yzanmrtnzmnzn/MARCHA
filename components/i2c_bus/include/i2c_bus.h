#pragma once
/*
 * Bus I2C compartido (driver i2c_master de ESP-IDF 5.x).
 * Lo usan la OLED y el IMU. El driver ya serializa las transacciones entre tareas.
 */
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#define I2C_BUS_TIMEOUT_MS 100

/* Crea el bus (idempotente: se puede llamar desde cada modulo). */
esp_err_t i2c_bus_init(void);

/* Handle del bus (NULL si no se ha inicializado). */
i2c_master_bus_handle_t i2c_bus_get(void);

/* Comprueba si hay un dispositivo que responde (ACK) en addr. */
esp_err_t i2c_bus_probe(uint8_t addr);

/* Rellena found[] con las direcciones que responden (0x08..0x77). Devuelve cuantas hay. */
int i2c_bus_scan(uint8_t *found, int max_found);

/* Anade un dispositivo al bus a la velocidad del bus. */
esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *out_dev);

/* Utilidades de registro (direccion de registro de 8 bits). */
esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value);
esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
