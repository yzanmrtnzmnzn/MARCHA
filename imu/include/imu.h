#pragma once
/*
 * IMU por I2C con deteccion automatica del chip.
 *
 * El modulo comprado puede no ser un MPU-6050 (vuestro modulo tiene SA0/INT1/INT2, que es
 * la nomenclatura de ST). Por eso imu_init() busca en 0x68/0x69/0x6A/0x6B y reconoce:
 *   - InvenSense MPU-6050 / MPU-6500 / MPU-9250 (WHO_AM_I en 0x75)
 *   - ST LSM6DS3 / LSM6DSL / LSM6DS3TR-C / LSM6DSO (WHO_AM_I en 0x0F)
 *   - NXP MMA8451Q / MMA8452Q / MMA8453Q en 0x1C/0x1D (WHO_AM_I en 0x0D). Solo acelerometro:
 *     NO tiene giroscopio (gx, gy, gz = 0; ver imu_has_gyro()).
 * Si encuentra algo que no conoce, lo dice por el log con su direccion e ID.
 *
 * Unidades: aceleracion en g, giro en grados/s.
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    IMU_CHIP_NONE = 0,
    IMU_CHIP_MPU6050,
    IMU_CHIP_MPU6500,
    IMU_CHIP_MPU9250,
    IMU_CHIP_LSM6DS3,
    IMU_CHIP_LSM6DSL,      // Tambien LSM6DS3TR-C (mismo WHO_AM_I y registros)
    IMU_CHIP_LSM6DSO,
    IMU_CHIP_MMA8451,
    IMU_CHIP_MMA8452,
    IMU_CHIP_MMA8453,
} imu_chip_t;

typedef struct {
    float ax, ay, az;   // g
    float gx, gy, gz;   // dps
} imu_sample_t;

/* Inicializa el bus I2C (si hace falta), detecta el chip y lo configura:
   +-2 g, +-500 dps (si tiene giroscopio), ~50-104 Hz. ESP_ERR_NOT_FOUND si no hay IMU reconocido. */
esp_err_t imu_init(void);

bool        imu_is_ready(void);
imu_chip_t  imu_get_chip(void);
const char *imu_chip_name(void);
uint8_t     imu_get_address(void);

/* false si el chip solo tiene acelerometro (MMA845x): las lecturas de giro valen 0. */
bool        imu_has_gyro(void);

esp_err_t imu_read(imu_sample_t *out);

/* Modulo del vector aceleracion (en reposo ~1 g). */
float imu_accel_magnitude(const imu_sample_t *s);

/* Configura la interrupcion de movimiento (wake-on-motion) en INT1, enclavada y activa
   a nivel alto, para despertar del deep sleep. threshold_mg: umbral aproximado en mg.
   Deja el giroscopio apagado. Para volver a leer normal, llamar otra vez a imu_init(). */
esp_err_t imu_enable_wake_on_motion(uint16_t threshold_mg);

/* Lee el registro de estado de interrupciones para liberar INT1 (si estaba enclavada). */
esp_err_t imu_clear_interrupt(void);

/* Nivel actual del pin INT1 (configura el GPIO como entrada la primera vez). */
int imu_int1_level(void);
