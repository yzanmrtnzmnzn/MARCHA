idf_component_register(SRCS "power_manager.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_gpio esp_hw_support esp_wifi board_pins)
