#include "time_sync.h"
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"

static const char *TAG = "time_sync";

/* Cualquier fecha anterior (1-1-2025) es la hora "desde el arranque", no la real */
#define TIME_VALID_AFTER_S 1735689600LL

static bool s_started = false;

static void on_sync(struct timeval *tv)
{
    time_t now = tv->tv_sec;
    struct tm local;
    localtime_r(&now, &local);
    char buf[32];
    strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", &local);
    ESP_LOGI(TAG, "Hora sincronizada: %s", buf);
}

esp_err_t time_sync_init(void)
{
    setenv("TZ", CONFIG_MARCHA_TIMEZONE, 1);
    tzset();
    if (time_sync_is_valid()) {
        ESP_LOGI(TAG, "Hora valida desde antes del deep sleep");
    }
    return ESP_OK;
}

esp_err_t time_sync_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_MARCHA_SNTP_SERVER);
    cfg.sync_cb = on_sync;
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err == ESP_OK) {
        s_started = true;
        ESP_LOGI(TAG, "SNTP iniciado (%s)", CONFIG_MARCHA_SNTP_SERVER);
    }
    return err;
}

bool time_sync_is_valid(void)
{
    return time(NULL) > TIME_VALID_AFTER_S;
}

int64_t time_sync_now_ms(void)
{
    if (!time_sync_is_valid()) {
        return -1;
    }
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000LL + tv.tv_usec / 1000;
}
