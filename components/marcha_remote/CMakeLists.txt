idf_component_register(SRCS "marcha_remote.c" "texto_oled.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_timer avisos marcha_reminders marcha_tests thingsboard)
