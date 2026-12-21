idf_component_register(SRCS "fsr.c" "fsr_calc.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_adc nvs_flash board_pins)
