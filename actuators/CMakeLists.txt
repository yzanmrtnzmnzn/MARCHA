idf_component_register(SRCS "actuators.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_gpio board_pins)
