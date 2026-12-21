idf_component_register(SRCS "gps.c" "nmea.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_timer board_pins)
