#include "hal_io.h"

#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_io";

/* TCA9555 寄存器 */
#define TCA_REG_INPUT0  0x00
#define TCA_REG_INPUT1  0x01
#define TCA_REG_OUTPUT1 0x03
#define TCA_REG_CONFIG0 0x06
#define TCA_REG_CONFIG1 0x07

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_tca1;
static i2c_master_dev_handle_t s_tca2;
static SemaphoreHandle_t s_mux; /* I2C1 串行化（PI 互斥量）：input(20) 与 power(4) 共用，防优先级反转 */

static esp_err_t tca_xfer_lock(uint32_t timeout_ms)
{
    if (s_mux == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return (xSemaphoreTake(s_mux, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void tca_xfer_unlock(void)
{
    (void)xSemaphoreGive(s_mux);
}

static esp_err_t tca_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = {reg, value};
    if (tca_xfer_lock(100) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit(dev, buf, sizeof(buf), 100);
    tca_xfer_unlock();
    return err;
}

static esp_err_t tca_read_timeout(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *out, size_t len, int timeout_ms)
{
    if (tca_xfer_lock((uint32_t)timeout_ms) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1, out, len, timeout_ms);
    tca_xfer_unlock();
    return err;
}

static esp_err_t tca_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *out, size_t len)
{
    return tca_read_timeout(dev, reg, out, len, 100);
}

static esp_err_t add_device(uint8_t addr, i2c_master_dev_handle_t *out)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, out);
}

esp_err_t yjc_io_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = BOARD_I2C1_PORT,
        .sda_io_num = BOARD_I2C1_PIN_SDA,
        .scl_io_num = BOARD_I2C1_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_bus), TAG, "i2c1 bus init failed");
    s_mux = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mux != NULL, ESP_ERR_NO_MEM, TAG, "bus mux");
    ESP_RETURN_ON_ERROR(add_device(BOARD_TCA1_ADDR, &s_tca1), TAG, "tca1 add failed");
    ESP_RETURN_ON_ERROR(add_device(BOARD_TCA2_ADDR, &s_tca2), TAG, "tca2 add failed");

    /* #1 全部输入；#2 P0 输入、P1_0 输出（背光），其余输入 */
    ESP_RETURN_ON_ERROR(tca_write(s_tca1, TCA_REG_CONFIG0, 0xFF), TAG, "tca1 cfg0");
    ESP_RETURN_ON_ERROR(tca_write(s_tca1, TCA_REG_CONFIG1, 0xFF), TAG, "tca1 cfg1");
    ESP_RETURN_ON_ERROR(tca_write(s_tca2, TCA_REG_CONFIG0, 0xFF), TAG, "tca2 cfg0");
    ESP_RETURN_ON_ERROR(tca_write(s_tca2, TCA_REG_CONFIG1, 0xFE), TAG, "tca2 cfg1");
    ESP_RETURN_ON_ERROR(tca_write(s_tca2, TCA_REG_OUTPUT1, 0x00), TAG, "tca2 out1");

    /* 直连按键：输入 + 上拉（按下接地） */
    gpio_config_t key_cfg = {
        .pin_bit_mask = (1ULL << BOARD_KEY_PIN_VIEW) | (1ULL << BOARD_KEY_PIN_MENU) | (1ULL << BOARD_KEY_PIN_BOOT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&key_cfg), TAG, "key gpio config failed");

    ESP_LOGI(TAG, "TCA9555 @0x%02X/0x%02X ready (backlight off)", BOARD_TCA1_ADDR, BOARD_TCA2_ADDR);
    return ESP_OK;
}

esp_err_t io_backlight_set(bool on)
{
    uint8_t out1 = 0;
    ESP_RETURN_ON_ERROR(tca_read(s_tca2, TCA_REG_OUTPUT1, &out1, 1), TAG, "read out1");
    if (on) {
        out1 |= (1U << BOARD_TCA2_P1_BACKLIGHT);
    } else {
        out1 &= ~(1U << BOARD_TCA2_P1_BACKLIGHT);
    }
    return tca_write(s_tca2, TCA_REG_OUTPUT1, out1);
}

esp_err_t io_read_expanders(uint16_t *tca1_ports, uint16_t *tca2_ports)
{
    uint8_t p[2] = {0};
    if (tca1_ports) {
        ESP_RETURN_ON_ERROR(tca_read(s_tca1, TCA_REG_INPUT0, p, 2), TAG, "tca1 read");
        *tca1_ports = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    }
    if (tca2_ports) {
        ESP_RETURN_ON_ERROR(tca_read(s_tca2, TCA_REG_INPUT0, p, 2), TAG, "tca2 read");
        *tca2_ports = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    }
    return ESP_OK;
}

esp_err_t io_read_expanders_fast(uint16_t *tca1_ports, uint16_t *tca2_ports)
{
    uint8_t p[2] = {0};
    if (tca1_ports) {
        esp_err_t err = tca_read_timeout(s_tca1, TCA_REG_INPUT0, p, 2, 2);
        if (err != ESP_OK) {
            return err;
        }
        *tca1_ports = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    }
    if (tca2_ports) {
        esp_err_t err = tca_read_timeout(s_tca2, TCA_REG_INPUT0, p, 2, 2);
        if (err != ESP_OK) {
            return err;
        }
        *tca2_ports = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    }
    return ESP_OK;
}

esp_err_t io_read_charge_status(uint8_t *status_bits)
{
    uint8_t p1 = 0;
    esp_err_t err = tca_read(s_tca2, TCA_REG_INPUT1, &p1, 1);
    if (err != ESP_OK) {
        /* 单次失败由 svc_power 保持上一态并于下一拍重试，按告警记录并带错误码便于排查 */
        ESP_LOGW(TAG, "tca2 p1 read: %s", esp_err_to_name(err));
        return err;
    }
    *status_bits = p1;
    return ESP_OK;
}

esp_err_t io_read_charge_status_fast(uint8_t *status_bits)
{
    uint8_t p1 = 0;
    esp_err_t err = tca_read_timeout(s_tca2, TCA_REG_INPUT1, &p1, 1, 2);
    if (err != ESP_OK) {
        return err;
    }
    *status_bits = p1;
    return ESP_OK;
}

esp_err_t io_probe_addr(uint8_t addr, bool *ack)
{
    if (s_bus == NULL || ack == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *ack = false;
    if (tca_xfer_lock(100) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    *ack = (i2c_master_probe(s_bus, addr, 100) == ESP_OK);
    tca_xfer_unlock();
    return ESP_OK;
}

esp_err_t io_probe_devices(bool *tca1_ack, bool *tca2_ack)
{
    bool a0 = false;
    bool a1 = false;
    esp_err_t err0 = io_probe_addr(BOARD_TCA1_ADDR, &a0);
    esp_err_t err1 = io_probe_addr(BOARD_TCA2_ADDR, &a1);
    if (tca1_ack != NULL) {
        *tca1_ack = a0;
    }
    if (tca2_ack != NULL) {
        *tca2_ack = a1;
    }
    return (err0 == ESP_OK || err1 == ESP_OK) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t io_read_charge_bits(io_charge_bits_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t raw = 0;
    esp_err_t err = io_read_charge_status(&raw);
    if (err != ESP_OK) {
        return err;
    }
    out->raw = raw;
    out->chrg_low = ((raw >> BOARD_TCA2_P1_TP5100_CHRG) & 1u) == 0u;
    out->ip_led_low = ((raw >> BOARD_TCA2_P1_IP2326_LED) & 1u) == 0u;
    out->pg_low = ((raw >> BOARD_TCA2_P1_CH224_PG) & 1u) == 0u;
    return ESP_OK;
}

esp_err_t io_read_direct_keys(uint8_t *key_bits)
{
    uint8_t bits = 0;
    if (gpio_get_level(BOARD_KEY_PIN_VIEW) == 0) {
        bits |= 1U << 0;
    }
    if (gpio_get_level(BOARD_KEY_PIN_MENU) == 0) {
        bits |= 1U << 1;
    }
    if (gpio_get_level(BOARD_KEY_PIN_BOOT) == 0) {
        bits |= 1U << 2;
    }
    *key_bits = bits;
    return ESP_OK;
}
