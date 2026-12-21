idf_component_register(SRCS "imu.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES i2c_bus board_pins esp_driver_gpio)
