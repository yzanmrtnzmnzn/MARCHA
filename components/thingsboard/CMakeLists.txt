# La OTA por MQTT solo se compila si se activa en menuconfig (ThingsBoard -> TB_OTA_ENABLE).
# Los REQUIRES no pueden depender de CONFIG_*, por eso json y ota_update se piden siempre.
set(srcs "thingsboard_mqtt.c" "tb_control.c")
if(CONFIG_TB_OTA_ENABLE)
    list(APPEND srcs "thingsboard_ota.c")
endif()

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES mqtt mbedtls esp_app_format app_events json ota_update)
