idf_component_register(SRCS "sensor_hub.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_timer nvs_flash esp_event
                                     app_events actuators buttons fsr gait gps imu board_pins
                                     oled_display sc_outbox power_manager thingsboard time_sync)
