#include "imu.h"
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "driver/gpio.h"
#include "i2c_bus.h"
#include "board_pins.h"

static const char *TAG = "imu";

/* ---- InvenSense MPU-60x0 / MPU-65x0 (RM-MPU-6000A y RM-MPU-6500) ---- */
#define MPU_REG_SMPLRT_DIV    0x19
#define MPU_REG_CONFIG        0x1A
#define MPU_REG_GYRO_CONFIG   0x1B
#define MPU_REG_ACCEL_CONFIG  0x1C
#define MPU_REG_MOT_THR       0x1F   // MPU-6050: MOT_THR (1 LSB ~ 2 mg) / MPU-6500: WOM_THR (1 LSB = 4 mg)
#define MPU_REG_MOT_DUR       0x20   // Solo MPU-6050 (1 LSB = 1 ms)
#define MPU_REG_INT_PIN_CFG   0x37
#define MPU_REG_INT_ENABLE    0x38
#define MPU_REG_INT_STATUS    0x3A
#define MPU_REG_ACCEL_XOUT_H  0x3B
#define MPU_REG_ACCEL_INTEL   0x69   // Solo MPU-6500/9250: ACCEL_INTEL_CTRL
#define MPU_REG_PWR_MGMT_1    0x6B
#define MPU_REG_PWR_MGMT_2    0x6C
#define MPU_REG_WHO_AM_I      0x75

#define MPU_ACC_LSB_PER_G     16384.0f   // +-2 g
#define MPU_GYR_LSB_PER_DPS   65.5f      // +-500 dps

/* ---- ST LSM6DS3 / LSM6DSL / LSM6DSO ---- */
#define LSM_REG_WHO_AM_I      0x0F
#define LSM_REG_CTRL1_XL      0x10
#define LSM_REG_CTRL2_G       0x11
#define LSM_REG_CTRL3_C       0x12
#define LSM_REG_WAKE_UP_SRC   0x1B
#define LSM_REG_OUTX_L_G      0x22   // 0x22..0x27 giro, 0x28..0x2D aceleracion
#define LSM_REG_TAP_CFG0_DSO  0x56   // Solo LSM6DSO: bit0 LIR
#define LSM_REG_TAP_CFG       0x58   // DS3/DSL: TAP_CFG (bit7 INTERRUPTS_ENABLE en DSL, bit0 LIR) / DSO: TAP_CFG2
#define LSM_REG_WAKE_UP_THS   0x5B
#define LSM_REG_WAKE_UP_DUR   0x5C
#define LSM_REG_MD1_CFG       0x5E

#define LSM_ACC_G_PER_LSB     0.000061f  // +-2 g: 0.061 mg/LSB
#define LSM_GYR_DPS_PER_LSB   0.0175f    // +-500 dps: 17.5 mdps/LSB

/* ---- NXP MMA8451Q / MMA8452Q / MMA8453Q (datasheet MMA8452Q y nota AN4071) ---- */
#define MMA_REG_OUT_X_MSB     0x01   // 0x01..0x06: X, Y, Z big-endian, justificados a la izquierda
#define MMA_REG_WHO_AM_I      0x0D
#define MMA_REG_XYZ_DATA_CFG  0x0E
#define MMA_REG_TRANS_CFG     0x1D   // Deteccion "transient" (con filtro paso alto)
#define MMA_REG_TRANS_SRC     0x1E   // Leerlo libera la interrupcion enclavada
#define MMA_REG_TRANS_THS     0x1F   // 0,063 g/LSB
#define MMA_REG_TRANS_COUNT   0x20
#define MMA_REG_CTRL1         0x2A   // bit0 ACTIVE, bits 5:3 ODR
#define MMA_REG_CTRL2         0x2B   // bit6 RST
#define MMA_REG_CTRL3         0x2C   // bit1 IPOL (1 = activa a nivel alto), bit0 PP_OD
#define MMA_REG_CTRL4         0x2D   // bit5 INT_EN_TRANS
#define MMA_REG_CTRL5         0x2E   // bit5 INT_CFG_TRANS (1 = INT1)

/* +-2 g: 1024 cuentas/g en 12 bits; con el dato justificado a la izquierda en 16 bits son
   16384 cuentas/g para cualquier modelo (14, 12 o 10 bits) */
#define MMA_ACC_LSB_PER_G     16384.0f
#define MMA_CTRL1_50HZ        0x20   // ODR = 50 Hz (DR = 100)

static i2c_master_dev_handle_t s_dev = NULL;
static imu_chip_t s_chip = IMU_CHIP_NONE;
static uint8_t s_addr = 0;
static bool s_int_gpio_ready = false;

static bool is_mpu(imu_chip_t c)
{
    return c == IMU_CHIP_MPU6050 || c == IMU_CHIP_MPU6500 || c == IMU_CHIP_MPU9250;
}

static bool is_mma(imu_chip_t c)
{
    return c == IMU_CHIP_MMA8451 || c == IMU_CHIP_MMA8452 || c == IMU_CHIP_MMA8453;
}

bool imu_has_gyro(void)
{
    return imu_is_ready() && !is_mma(s_chip);
}

const char *imu_chip_name(void)
{
    switch (s_chip) {
    case IMU_CHIP_MPU6050: return "MPU-6050";
    case IMU_CHIP_MPU6500: return "MPU-6500";
    case IMU_CHIP_MPU9250: return "MPU-9250";
    case IMU_CHIP_LSM6DS3: return "LSM6DS3";
    case IMU_CHIP_LSM6DSL: return "LSM6DSL/DS3TR-C";
    case IMU_CHIP_LSM6DSO: return "LSM6DSO";
    case IMU_CHIP_MMA8451: return "MMA8451Q";
    case IMU_CHIP_MMA8452: return "MMA8452Q";
    case IMU_CHIP_MMA8453: return "MMA8453Q";
    default:               return "ninguno";
    }
}

imu_chip_t imu_get_chip(void)   { return s_chip; }
uint8_t    imu_get_address(void) { return s_addr; }
bool       imu_is_ready(void)    { return s_chip != IMU_CHIP_NONE && s_dev != NULL; }

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    return i2c_bus_write_reg(s_dev, reg, val);
}

static imu_chip_t chip_from_ids(uint8_t mpu_id, bool mpu_ok, uint8_t lsm_id, bool lsm_ok)
{
    /* MPU en 0x68/0x69 y LSM6 en 0x6A/0x6B */
    if (mpu_ok) {
        if (mpu_id == 0x68) return IMU_CHIP_MPU6050;
        if (mpu_id == 0x70) return IMU_CHIP_MPU6500;
        if (mpu_id == 0x71 || mpu_id == 0x73) return IMU_CHIP_MPU9250;
    }
    if (lsm_ok) {
        if (lsm_id == 0x69) return IMU_CHIP_LSM6DS3;
        if (lsm_id == 0x6A) return IMU_CHIP_LSM6DSL;
        if (lsm_id == 0x6C) return IMU_CHIP_LSM6DSO;
    }
    return IMU_CHIP_NONE;
}

static imu_chip_t chip_from_mma_id(uint8_t id)
{
    switch (id) {
    case 0x1A: return IMU_CHIP_MMA8451;
    case 0x2A: return IMU_CHIP_MMA8452;
    case 0x3A: return IMU_CHIP_MMA8453;
    default:   return IMU_CHIP_NONE;
    }
}

static esp_err_t detect(void)
{
    static const uint8_t addrs[] = { 0x68, 0x69, 0x6A, 0x6B, 0x1C, 0x1D };

    for (size_t i = 0; i < sizeof(addrs); i++) {
        if (i2c_bus_probe(addrs[i]) != ESP_OK) {
            continue;
        }
        i2c_master_dev_handle_t dev;
        ESP_RETURN_ON_ERROR(i2c_bus_add_device(addrs[i], &dev), TAG, "add_device");

        uint8_t mpu_id = 0, lsm_id = 0, mma_id = 0;
        imu_chip_t chip = IMU_CHIP_NONE;
        if (addrs[i] == 0x1C || addrs[i] == 0x1D) {
            bool ok = i2c_bus_read_regs(dev, MMA_REG_WHO_AM_I, &mma_id, 1) == ESP_OK;
            chip = ok ? chip_from_mma_id(mma_id) : IMU_CHIP_NONE;
            if (chip == IMU_CHIP_NONE) {
                i2c_bus_read_regs(dev, LSM_REG_WHO_AM_I, &lsm_id, 1);
                ESP_LOGW(TAG, "Dispositivo en 0x%02X con ID 0x%02X (reg 0x0D) / 0x%02X (reg 0x0F) "
                         "no reconocido: apunta estos valores", addrs[i], mma_id, lsm_id);
                i2c_master_bus_rm_device(dev);
                continue;
            }
        } else {
            bool mpu_ok = i2c_bus_read_regs(dev, MPU_REG_WHO_AM_I, &mpu_id, 1) == ESP_OK;
            bool lsm_ok = i2c_bus_read_regs(dev, LSM_REG_WHO_AM_I, &lsm_id, 1) == ESP_OK;
            chip = chip_from_ids(mpu_id, mpu_ok, lsm_id, lsm_ok);
        }

        if (chip != IMU_CHIP_NONE) {
            s_dev = dev;
            s_addr = addrs[i];
            s_chip = chip;
            ESP_LOGI(TAG, "Detectado %s en 0x%02X", imu_chip_name(), s_addr);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "Dispositivo en 0x%02X con ID 0x%02X (reg 0x75) / 0x%02X (reg 0x0F) "
                 "no reconocido: apunta estos valores", addrs[i], mpu_id, lsm_id);
        i2c_master_bus_rm_device(dev);
    }
    return ESP_ERR_NOT_FOUND;
}

static esp_err_t config_mpu(void)
{
    ESP_RETURN_ON_ERROR(wr(MPU_REG_PWR_MGMT_1, 0x80), TAG, "reset");   // DEVICE_RESET
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_RETURN_ON_ERROR(wr(MPU_REG_PWR_MGMT_1, 0x01), TAG, "wake");    // Reloj PLL del giro X, sin sleep
    ESP_RETURN_ON_ERROR(wr(MPU_REG_PWR_MGMT_2, 0x00), TAG, "pm2");     // Todos los ejes activos
    ESP_RETURN_ON_ERROR(wr(MPU_REG_CONFIG, 0x03), TAG, "dlpf");        // DLPF ~44 Hz -> muestreo interno 1 kHz
    ESP_RETURN_ON_ERROR(wr(MPU_REG_SMPLRT_DIV, 19), TAG, "smplrt");    // 1 kHz / (1 + 19) = 50 Hz
    ESP_RETURN_ON_ERROR(wr(MPU_REG_GYRO_CONFIG, 0x08), TAG, "gyro");   // +-500 dps
    ESP_RETURN_ON_ERROR(wr(MPU_REG_ACCEL_CONFIG, 0x00), TAG, "acc");   // +-2 g
    ESP_RETURN_ON_ERROR(wr(MPU_REG_INT_ENABLE, 0x00), TAG, "int");
    return ESP_OK;
}

static esp_err_t mma_set_active(bool active)
{
    /* Los registros del MMA845x solo se pueden cambiar en STANDBY (ACTIVE = 0) */
    return wr(MMA_REG_CTRL1, active ? (MMA_CTRL1_50HZ | 0x01) : MMA_CTRL1_50HZ);
}

static esp_err_t config_mma(void)
{
    ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL2, 0x40), TAG, "reset");          // RST
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(mma_set_active(false), TAG, "standby");
    ESP_RETURN_ON_ERROR(wr(MMA_REG_XYZ_DATA_CFG, 0x00), TAG, "fs");      // +-2 g
    ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL3, 0x02), TAG, "ipol");           // INT activas a nivel alto
    ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL4, 0x00), TAG, "int off");
    ESP_RETURN_ON_ERROR(mma_set_active(true), TAG, "active");            // 50 Hz
    vTaskDelay(pdMS_TO_TICKS(30));                                       // Primera muestra
    return ESP_OK;
}

static esp_err_t config_lsm(void)
{
    ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL3_C, 0x01), TAG, "sw_reset");   // SW_RESET
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL3_C, 0x44), TAG, "ctrl3");      // BDU + IF_INC
    ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL1_XL, 0x40), TAG, "ctrl1");     // 104 Hz, +-2 g
    ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL2_G, 0x44), TAG, "ctrl2");      // 104 Hz, +-500 dps
    ESP_RETURN_ON_ERROR(wr(LSM_REG_MD1_CFG, 0x00), TAG, "md1");
    return ESP_OK;
}

esp_err_t imu_init(void)
{
    ESP_RETURN_ON_ERROR(i2c_bus_init(), TAG, "bus I2C");

    if (s_dev == NULL) {
        esp_err_t err = detect();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "No se encuentra ningun IMU reconocido (0x1C/0x1D, 0x68-0x6B)");
            return err;
        }
    }
    esp_err_t err = is_mpu(s_chip) ? config_mpu() : is_mma(s_chip) ? config_mma() : config_lsm();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Error configurando %s: %s", imu_chip_name(), esp_err_to_name(err));
    }
    return err;
}

static int16_t be16(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static int16_t le16(const uint8_t *p) { return (int16_t)((p[1] << 8) | p[0]); }

esp_err_t imu_read(imu_sample_t *out)
{
    if (!imu_is_ready() || out == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (is_mma(s_chip)) {
        uint8_t b[6];    // XH XL YH YL ZH ZL, big-endian
        ESP_RETURN_ON_ERROR(i2c_bus_read_regs(s_dev, MMA_REG_OUT_X_MSB, b, sizeof(b)), TAG, "read");
        out->ax = be16(&b[0]) / MMA_ACC_LSB_PER_G;
        out->ay = be16(&b[2]) / MMA_ACC_LSB_PER_G;
        out->az = be16(&b[4]) / MMA_ACC_LSB_PER_G;
        out->gx = out->gy = out->gz = 0.0f;    // Sin giroscopio
    } else if (is_mpu(s_chip)) {
        uint8_t b[14];   // AX AY AZ TEMP GX GY GZ, big-endian
        ESP_RETURN_ON_ERROR(i2c_bus_read_regs(s_dev, MPU_REG_ACCEL_XOUT_H, b, sizeof(b)), TAG, "read");
        out->ax = be16(&b[0]) / MPU_ACC_LSB_PER_G;
        out->ay = be16(&b[2]) / MPU_ACC_LSB_PER_G;
        out->az = be16(&b[4]) / MPU_ACC_LSB_PER_G;
        out->gx = be16(&b[8]) / MPU_GYR_LSB_PER_DPS;
        out->gy = be16(&b[10]) / MPU_GYR_LSB_PER_DPS;
        out->gz = be16(&b[12]) / MPU_GYR_LSB_PER_DPS;
    } else {
        uint8_t b[12];   // GX GY GZ AX AY AZ, little-endian
        ESP_RETURN_ON_ERROR(i2c_bus_read_regs(s_dev, LSM_REG_OUTX_L_G, b, sizeof(b)), TAG, "read");
        out->gx = le16(&b[0]) * LSM_GYR_DPS_PER_LSB;
        out->gy = le16(&b[2]) * LSM_GYR_DPS_PER_LSB;
        out->gz = le16(&b[4]) * LSM_GYR_DPS_PER_LSB;
        out->ax = le16(&b[6]) * LSM_ACC_G_PER_LSB;
        out->ay = le16(&b[8]) * LSM_ACC_G_PER_LSB;
        out->az = le16(&b[10]) * LSM_ACC_G_PER_LSB;
    }
    return ESP_OK;
}

float imu_accel_magnitude(const imu_sample_t *s)
{
    return sqrtf(s->ax * s->ax + s->ay * s->ay + s->az * s->az);
}

static uint8_t clamp_u8(uint32_t v, uint8_t lo, uint8_t hi)
{
    return (uint8_t)(v < lo ? lo : (v > hi ? hi : v));
}

esp_err_t imu_enable_wake_on_motion(uint16_t threshold_mg)
{
    if (!imu_is_ready()) {
        return ESP_ERR_INVALID_STATE;
    }
    switch (s_chip) {
    case IMU_CHIP_MPU6050:
        /* Deteccion de movimiento del MPU-6050 (registros 0x1F/0x20, documentados en el
           register map rev. 3.x). INT activa a nivel alto, push-pull y enclavada. */
        ESP_RETURN_ON_ERROR(wr(MPU_REG_ACCEL_CONFIG, 0x01), TAG, "hpf");  // +-2 g, filtro paso alto 5 Hz
        ESP_RETURN_ON_ERROR(wr(MPU_REG_MOT_THR, clamp_u8(threshold_mg / 2, 1, 255)), TAG, "thr");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_MOT_DUR, 1), TAG, "dur");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_INT_PIN_CFG, 0x20), TAG, "pin");   // LATCH_INT_EN
        ESP_RETURN_ON_ERROR(wr(MPU_REG_PWR_MGMT_2, 0x07), TAG, "gyro off");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_INT_ENABLE, 0x40), TAG, "mot_en"); // MOT_EN
        break;
    case IMU_CHIP_MMA8451:
    case IMU_CHIP_MMA8452:
    case IMU_CHIP_MMA8453: {
        /* Funcion "transient": usa el filtro paso alto, asi la gravedad no dispara la
           interrupcion (la de "motion" sin filtro saltaria siempre con 1 g en el eje Z).
           INT1 activa a nivel alto, push-pull y enclavada hasta leer TRANSIENT_SRC. */
        uint8_t ths = clamp_u8((uint32_t)(threshold_mg / 63.0f + 0.5f), 1, 127);
        ESP_RETURN_ON_ERROR(mma_set_active(false), TAG, "standby");
        ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL3, 0x02), TAG, "ipol");        // Activa a nivel alto
        ESP_RETURN_ON_ERROR(wr(MMA_REG_TRANS_CFG, 0x1E), TAG, "trans");   // ELE + Z + Y + X, con HPF
        ESP_RETURN_ON_ERROR(wr(MMA_REG_TRANS_THS, ths), TAG, "ths");
        ESP_RETURN_ON_ERROR(wr(MMA_REG_TRANS_COUNT, 1), TAG, "count");
        ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL4, 0x20), TAG, "int_en");      // INT_EN_TRANS
        ESP_RETURN_ON_ERROR(wr(MMA_REG_CTRL5, 0x20), TAG, "int1");        // A INT1
        ESP_RETURN_ON_ERROR(mma_set_active(true), TAG, "active");
        break;
    }
    case IMU_CHIP_MPU6500:
    case IMU_CHIP_MPU9250:
        /* Wake-on-Motion del MPU-6500 (registros ACCEL_INTEL_CTRL y WOM_THR) */
        ESP_RETURN_ON_ERROR(wr(MPU_REG_PWR_MGMT_2, 0x07), TAG, "gyro off");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_INT_PIN_CFG, 0x20), TAG, "pin");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_INT_ENABLE, 0x40), TAG, "wom_en");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_ACCEL_INTEL, 0xC0), TAG, "intel");
        ESP_RETURN_ON_ERROR(wr(MPU_REG_MOT_THR, clamp_u8(threshold_mg / 4, 1, 255)), TAG, "thr");
        break;
    default: {
        /* Wake-up de ST: 1 LSB de WAKE_UP_THS = FS/64 = 31,25 mg a +-2 g */
        uint8_t ths = clamp_u8((uint32_t)(threshold_mg / 31.25f + 0.5f), 1, 63);
        ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL2_G, 0x00), TAG, "gyro off");
        ESP_RETURN_ON_ERROR(wr(LSM_REG_CTRL1_XL, 0x20), TAG, "26Hz");     // 26 Hz, +-2 g
        if (s_chip == IMU_CHIP_LSM6DSO) {
            ESP_RETURN_ON_ERROR(wr(LSM_REG_TAP_CFG0_DSO, 0x01), TAG, "lir");
            ESP_RETURN_ON_ERROR(wr(LSM_REG_TAP_CFG, 0x80), TAG, "int_en");
        } else if (s_chip == IMU_CHIP_LSM6DSL) {
            ESP_RETURN_ON_ERROR(wr(LSM_REG_TAP_CFG, 0x81), TAG, "int_en+lir");
        } else {
            ESP_RETURN_ON_ERROR(wr(LSM_REG_TAP_CFG, 0x01), TAG, "lir");
        }
        ESP_RETURN_ON_ERROR(wr(LSM_REG_WAKE_UP_DUR, 0x00), TAG, "dur");
        ESP_RETURN_ON_ERROR(wr(LSM_REG_WAKE_UP_THS, ths), TAG, "ths");
        ESP_RETURN_ON_ERROR(wr(LSM_REG_MD1_CFG, 0x20), TAG, "int1_wu");    // INT1_WU
        break;
    }
    }
    ESP_LOGI(TAG, "Wake-on-motion activo en INT1 (umbral ~%u mg)", threshold_mg);
    return imu_clear_interrupt();
}

esp_err_t imu_clear_interrupt(void)
{
    if (!imu_is_ready()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t v;
    uint8_t reg = is_mpu(s_chip) ? MPU_REG_INT_STATUS : is_mma(s_chip) ? MMA_REG_TRANS_SRC : LSM_REG_WAKE_UP_SRC;
    return i2c_bus_read_regs(s_dev, reg, &v, 1);
}

int imu_int1_level(void)
{
    if (!s_int_gpio_ready) {
        gpio_config_t io = {
            .pin_bit_mask = 1ULL << BOARD_IMU_INT1,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,     // GPIO34 no tiene pull internas
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        if (gpio_config(&io) != ESP_OK) {
            return -1;
        }
        s_int_gpio_ready = true;
    }
    return gpio_get_level(BOARD_IMU_INT1);
}
