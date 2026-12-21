#pragma once
#include <stdbool.h>
#include "esp_err.h"

esp_err_t wifi_manager_init(void);

bool wifi_manager_connect_saved(void);//True si se conecta a una red
esp_err_t wifi_manager_start_ap(void);

/* Datos del Access Point de configuracion (validos tras wifi_manager_start_ap) */
const char *wifi_manager_get_ap_ssid(void);
const char *wifi_manager_get_ap_password(void);
int wifi_manager_ap_num_clients(void);//Clientes conectados ahora mismo al AP
