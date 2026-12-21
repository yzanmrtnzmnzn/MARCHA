idf_component_register(SRCS "wifi_manager.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_wifi esp_event esp_netif esp_timer bootloader_support config_store app_events)
