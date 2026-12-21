#pragma once
/*
 * Mapa de pines de MARCHA (placa AZ-Delivery ESP32 NodeMCU, WROOM-32).
 * Unico sitio donde se definen los GPIO: si se recablea algo, se cambia solo aqui.
 * Ver docs/conexiones-y-pruebas.md para el esquema completo.
 */
#include "sdkconfig.h"
#include "driver/gpio.h"

/* Los pines de este fichero son los de la placa ESP32 (WROOM-32). Otro target (ESP32-C6, S3...)
   no tiene GPIO32-39 y el error del compilador seria confuso: se avisa aqui. */
#if !CONFIG_IDF_TARGET_ESP32
#error "MARCHA es para ESP32 (WROOM-32). Ejecuta: idf.py set-target esp32"
#endif

/* Bus I2C compartido: OLED (0x3C) + IMU */
#define BOARD_I2C_PORT        I2C_NUM_0
#define BOARD_I2C_SDA         GPIO_NUM_21
#define BOARD_I2C_SCL         GPIO_NUM_22
#define BOARD_I2C_FREQ_HZ     400000

/* IMU: INT1 despierta del deep sleep (GPIO34 es RTC y solo entrada, sin pull-up/down interno) */
#define BOARD_IMU_INT1        GPIO_NUM_34
#define BOARD_IMU_INT2        GPIO_NUM_39   // Opcional, sin uso en el firmware

/* GPS Adafruit 746 por UART2 a 9600 baudios. EN a nivel bajo = GPS apagado */
#define BOARD_GPS_UART        UART_NUM_2
#define BOARD_GPS_RX          GPIO_NUM_16   // Recibe lo que transmite el GPS (TX del GPS)
#define BOARD_GPS_TX          GPIO_NUM_17   // Va al RX del GPS
#define BOARD_GPS_EN          GPIO_NUM_25
#define BOARD_GPS_BAUD        9600

/* FSR402: divisor 3V3 -> FSR -> GPIO36 -> 10k -> GND. GPIO36 = ADC1 canal 0 */
#define BOARD_FSR_GPIO        GPIO_NUM_36
#define BOARD_FSR_ADC_UNIT    ADC_UNIT_1
#define BOARD_FSR_ADC_CHANNEL ADC_CHANNEL_0
#define BOARD_FSR_VCC_MV      3300
#define BOARD_FSR_RPULL_OHM   10000

/* Pulsadores a GND (activos a nivel bajo) con pull-up. GPIO33 es RTC: despierta con ext0 */
#define BOARD_BTN_SOS         GPIO_NUM_33
#define BOARD_BTN_AUX         GPIO_NUM_32

/* Actuadores a traves de transistor BC337 (nivel alto = encendido) */
#define BOARD_BUZZER          GPIO_NUM_19
#define BOARD_MOTOR           GPIO_NUM_18
