#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "esp_event.h"

ESP_EVENT_DECLARE_BASE(APP_EVENTS);

typedef enum {
    /* Eventos de la base: ya se publican (wifi_manager y thingsboard). No llevan datos. */
    APP_EVT_WIFI_CONNECTED = 0,
    APP_EVT_WIFI_DISCONNECTED,
    APP_EVT_MQTT_CONNECTED,
    APP_EVT_MQTT_DISCONNECTED,

    /* PLACEHOLDERS del proyecto final: todavia NO los publica nadie.
       Cada componente (IMU, FSR, GPS, SOS, bateria) publicara el suyo y definira
       aqui la estructura de datos que lo acompana cuando se implemente. */
    APP_EVT_IMU_ACTIVITY,       // IMU: apoyos de la muleta/pasos, tramos de marcha, cadencia
    APP_EVT_GRIP_LOAD,          // FSR: carga de apoyo sobre la empunadura de la muleta
    APP_EVT_GPS_FIX,            // GPS: nueva posicion
    APP_EVT_SOS_PRESSED,        // Pulsador SOS
    APP_EVT_BATTERY_LEVEL,      // Nivel de bateria / bateria baja
} app_event_id_t; //lista con los eventos de la aplicacion

esp_err_t app_events_init(void);
esp_err_t app_events_post(app_event_id_t id, const void *data, size_t size);
esp_err_t app_events_subscribe(app_event_id_t id, esp_event_handler_t handler, void *arg);
