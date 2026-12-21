#pragma once
/*
 * Causa del arranque y entrada en deep sleep.
 *
 * Fuentes para despertar:
 *   - Boton SOS (GPIO33, ext0, nivel bajo).
 *   - INT1 del IMU (GPIO34, ext1, nivel alto): wake-on-motion configurado con
 *     imu_enable_wake_on_motion() antes de dormir.
 * Durante el sueno el pin EN del GPS (GPIO25) se mantiene a nivel bajo (GPS apagado).
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    POWER_BOOT_POWER_ON = 0,   // Encendido / boton EN de la placa
    POWER_BOOT_RESTART,        // esp_restart() (portal, OTA...)
    POWER_BOOT_WAKE_SOS,       // Despierta con el boton SOS
    POWER_BOOT_WAKE_MOTION,    // Despierta con el movimiento (IMU)
    POWER_BOOT_WAKE_OTHER,     // Otra fuente de deep sleep
    POWER_BOOT_PANIC,          // Excepcion o watchdog
    POWER_BOOT_BROWNOUT,       // Caida de tension (power bank flojo o mal cable)
    POWER_BOOT_OTHER,
} power_boot_t;

/* Llamar al principio de app_main, ANTES de iniciar botones, GPS e IMU: libera los pines
   que quedaron en modo RTC o retenidos por el deep sleep. */
esp_err_t power_manager_init(void);

power_boot_t power_manager_boot_cause(void);
const char  *power_manager_boot_cause_str(void);

/* Numero de veces que se ha despertado del deep sleep desde el ultimo encendido. */
unsigned power_manager_wake_count(void);

/* Anade el temporizador como otra fuente para despertar en el siguiente deep sleep (0 = no). */
void power_manager_set_timer_wakeup(uint32_t seconds);

/* Duerme hasta que se pulse SOS o (si imu_wake) se active INT1. Apaga el WiFi antes.
   No vuelve: al despertar el ESP32 arranca de nuevo desde app_main. */
void power_manager_deep_sleep(bool imu_wake);
