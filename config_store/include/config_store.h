#pragma once
#include <stddef.h>
#include "esp_err.h"

#define CFG_SSID_MAX_LEN  33
#define CFG_PASS_MAX_LEN  65
#define CFG_VALUE_MAX_LEN 65
#define CFG_KEY_AP_PASS  "ap_pass"  

esp_err_t config_store_init(void);
esp_err_t config_store_load(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
esp_err_t config_store_save(const char *ssid, const char *pass);
esp_err_t config_store_get_str(const char *key, char *out, size_t out_len);
esp_err_t config_store_set_str(const char *key, const char *value);