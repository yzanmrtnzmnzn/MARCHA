#pragma once
/*
 * Logica de la muleta: une los sensores, el algoritmo de marcha, el SOS, la pantalla,
 * la telemetria a ThingsBoard y el deep sleep.
 *
 * Tareas FreeRTOS:
 *   sampling (50 Hz)  IMU + FSR -> algoritmo de marcha (gait)            [mutex s_lock]
 *   control  (100 ms) botones (cola) -> SOS, prueba de agarre, ventanas de telemetria,
 *                     pantalla OLED y decision de dormir
 *   net               cola persistente (outbox, en memoria RTC) -> ThingsBoard por MQTT
 * Los botones llegan por una cola desde la tarea del componente buttons.
 *
 * Cada sensor es opcional: si no responde se avisa por el log y el resto sigue funcionando.
 */
#include <stdbool.h>
#include "esp_err.h"

/* Devuelve true si AHORA no se puede dormir (p. ej. hay un movil conectado al portal). */
typedef bool (*sensor_hub_sleep_veto_t)(void);

/* Inicia sensores, botones, actuadores y tareas. Llamar ANTES de conectar el WiFi (el
   WiFi tarda hasta 15 s y un SOS durante ese tiempo no se debe perder). NVS, app_events,
   power_manager, i2c_bus y la OLED deben estar ya iniciados. */
esp_err_t sensor_hub_start(void);

/* Modo portal: la pantalla deja libres las lineas 2-5 (datos del Access Point). */
void sensor_hub_set_portal_mode(bool portal);

/* Activa el deep sleep por inactividad (menuconfig -> MARCHA - Energia). veto puede ser NULL. */
void sensor_hub_set_auto_sleep(bool enable, sensor_hub_sleep_veto_t veto);
