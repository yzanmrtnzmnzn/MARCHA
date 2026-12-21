#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
esp_err_t marcha_reminders_init(void);
bool marcha_reminders_rpc(const char *json,size_t len,const char *reply_topic);
void marcha_reminders_tick(int64_t now_ms);
/* Segundos hasta la proxima alarma activa: 0 si le toca ahora, -1 si no hay ninguna o no hay hora
   valida. Sirve para no dormirse antes y para programar el despertar del deep sleep. */
int32_t marcha_reminders_next_s(void);
/* true si queda alguna orden remota sin procesar. */
bool marcha_reminders_busy(void);
