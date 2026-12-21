#include "fsr.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "nvs.h"
#include "board_pins.h"

static const char *TAG = "fsr";

#define FSR_SAMPLES        8
#define FSR_NVS_NAMESPACE  "fsr"
#define FSR_ATTEN          ADC_ATTEN_DB_12   // Rango ~0-3,1 V en ESP32

static adc_oneshot_unit_handle_t s_adc = NULL;
static adc_cali_handle_t s_cali = NULL;
static int s_zero_mv = 0;
static int s_full_mv = 0;    // 0 = sin calibrar

static void load_calibration(void)
{
    nvs_handle_t h;
    if (nvs_open(FSR_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    int32_t z = 0, f = 0;
    if (nvs_get_i32(h, "zero_mv", &z) == ESP_OK && nvs_get_i32(h, "full_mv", &f) == ESP_OK) {
        s_zero_mv = z;
        s_full_mv = f;
    }
    nvs_close(h);
}

static esp_err_t save_calibration(void)
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(FSR_NVS_NAMESPACE, NVS_READWRITE, &h), TAG, "nvs_open");
    esp_err_t err = nvs_set_i32(h, "zero_mv", s_zero_mv);
    if (err == ESP_OK) err = nvs_set_i32(h, "full_mv", s_full_mv);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t fsr_init(void)
{
    if (s_adc != NULL) {
        return ESP_OK;
    }
    adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = BOARD_FSR_ADC_UNIT };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_cfg, &s_adc), TAG, "adc unit");

    adc_oneshot_chan_cfg_t ch_cfg = { .atten = FSR_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, BOARD_FSR_ADC_CHANNEL, &ch_cfg), TAG, "adc ch");

    /* En el ESP32 el esquema disponible es "line fitting" (usa Vref/Two Point de eFuse) */
    adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = BOARD_FSR_ADC_UNIT,
        .atten = FSR_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali) != ESP_OK) {
        s_cali = NULL;
        ESP_LOGW(TAG, "Sin calibracion de eFuse: los mV seran aproximados");
    }
    load_calibration();
    ESP_LOGI(TAG, "FSR listo en GPIO%d (calibracion: 0%%=%d mV, 100%%=%d mV%s)", BOARD_FSR_GPIO,
             s_zero_mv, s_full_mv, fsr_is_calibrated() ? "" : ", SIN CALIBRAR");
    return ESP_OK;
}

bool fsr_is_ready(void)
{
    return s_adc != NULL;
}

esp_err_t fsr_read_mv(int *out_mv)
{
    if (s_adc == NULL || out_mv == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    int sum = 0;
    for (int i = 0; i < FSR_SAMPLES; i++) {
        int raw = 0;
        ESP_RETURN_ON_ERROR(adc_oneshot_read(s_adc, BOARD_FSR_ADC_CHANNEL, &raw), TAG, "read");
        int mv = 0;
        if (s_cali != NULL) {
            adc_cali_raw_to_voltage(s_cali, raw, &mv);
        } else {
            mv = raw * 3100 / 4095;   // Aproximacion lineal sin calibrar
        }
        sum += mv;
    }
    *out_mv = sum / FSR_SAMPLES;
    return ESP_OK;
}

esp_err_t fsr_read(fsr_reading_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(fsr_read_mv(&out->mv), TAG, "read_mv");
    out->ohm = fsr_calc_resistance_ohm(out->mv, BOARD_FSR_VCC_MV, BOARD_FSR_RPULL_OHM);
    out->load_pct = fsr_is_calibrated() ? fsr_calc_load_pct(out->mv, s_zero_mv, s_full_mv) : -1.0f;
    return ESP_OK;
}

esp_err_t fsr_calibrate_zero(void)
{
    int mv;
    ESP_RETURN_ON_ERROR(fsr_read_mv(&mv), TAG, "read");
    s_zero_mv = mv;
    ESP_LOGI(TAG, "Calibracion 0%% = %d mV", mv);
    return save_calibration();
}

esp_err_t fsr_calibrate_full(void)
{
    int mv;
    ESP_RETURN_ON_ERROR(fsr_read_mv(&mv), TAG, "read");
    if (mv <= s_zero_mv + 50) {
        ESP_LOGW(TAG, "Lectura de 100%% (%d mV) demasiado cerca del 0%% (%d mV): no se guarda",
                 mv, s_zero_mv);
        return ESP_ERR_INVALID_STATE;
    }
    s_full_mv = mv;
    ESP_LOGI(TAG, "Calibracion 100%% = %d mV", mv);
    return save_calibration();
}

void fsr_get_calibration(int *zero_mv, int *full_mv)
{
    if (zero_mv) *zero_mv = s_zero_mv;
    if (full_mv) *full_mv = s_full_mv;
}

bool fsr_is_calibrated(void)
{
    return s_full_mv > s_zero_mv;
}
