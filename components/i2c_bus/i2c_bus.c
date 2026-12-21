#include "i2c_bus.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "board_pins.h"

static const char *TAG = "i2c_bus";

static i2c_master_bus_handle_t s_bus = NULL;
static portMUX_TYPE s_init_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_initializing = false;

esp_err_t i2c_bus_init(void)
{
    /* Evita crear el bus dos veces si dos tareas lo inicializan a la vez */
    taskENTER_CRITICAL(&s_init_lock);
    if (s_bus != NULL || s_initializing) {
        taskEXIT_CRITICAL(&s_init_lock);
        while (s_bus == NULL && s_initializing) {
            vTaskDelay(1);
        }
        return (s_bus != NULL) ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    s_initializing = true;
    taskEXIT_CRITICAL(&s_init_lock);

    i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = BOARD_I2C_PORT,
        .scl_io_num = BOARD_I2C_SCL,
        .sda_io_num = BOARD_I2C_SDA,
        .glitch_ignore_cnt = 7,
        // Las pull-up internas (~45 kOhm) son debiles; los modulos OLED/IMU suelen llevar las suyas
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_new_master_bus(&cfg, &bus);
    if (err == ESP_OK) {
        s_bus = bus;
        ESP_LOGI(TAG, "Bus I2C%d listo (SDA=%d, SCL=%d, %d Hz)", BOARD_I2C_PORT,
                 BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_FREQ_HZ);
    } else {
        ESP_LOGE(TAG, "No se pudo crear el bus I2C: %s", esp_err_to_name(err));
    }
    s_initializing = false;
    return err;
}

i2c_master_bus_handle_t i2c_bus_get(void)
{
    return s_bus;
}

esp_err_t i2c_bus_probe(uint8_t addr)
{
    if (s_bus == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_probe(s_bus, addr, I2C_BUS_TIMEOUT_MS);
}

int i2c_bus_scan(uint8_t *found, int max_found)
{
    int n = 0;
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        if (i2c_bus_probe(addr) == ESP_OK) {
            if (found != NULL && n < max_found) {
                found[n] = addr;
            }
            n++;
        }
    }
    return n;
}

esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *out_dev)
{
    if (s_bus == NULL || out_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = BOARD_I2C_FREQ_HZ,
    };
    return i2c_master_bus_add_device(s_bus, &dev_cfg, out_dev);
}

esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = { reg, value };
    return i2c_master_transmit(dev, buf, sizeof(buf), I2C_BUS_TIMEOUT_MS);
}

esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, I2C_BUS_TIMEOUT_MS);
}
