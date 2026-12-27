#include "hal_input.h"

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "hal_input";

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_adc;
static i2c_master_dev_handle_t s_mpu;
static SemaphoreHandle_t s_mux; /* I2C0 串行化（PI 互斥量）：input(20) 与诊断/MPU 读取共用 */
static bool s_mpu_woken;        /* MPU6050 唤醒一次即可，避免每次读取都 10ms 延时 */

static esp_err_t bus_lock(uint32_t timeout_ms)
{
    if (s_mux == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return (xSemaphoreTake(s_mux, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void bus_unlock(void)
{
    (void)xSemaphoreGive(s_mux);
}

esp_err_t yjc_input_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = BOARD_I2C0_PORT,
        .sda_io_num = BOARD_I2C0_PIN_SDA,
        .scl_io_num = BOARD_I2C0_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_bus), TAG, "i2c0 bus init");
    s_mux = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mux != NULL, ESP_ERR_NO_MEM, TAG, "i2c0 mux");

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_ADS7828_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_bus, &dev_cfg, &s_adc), TAG, "ads7828 add");

    ESP_LOGI(TAG, "ADS7828 @0x%02X ready (I2C0 sda=%d scl=%d)", BOARD_ADS7828_ADDR, BOARD_I2C0_PIN_SDA,
             BOARD_I2C0_PIN_SCL);
    return ESP_OK;
}

/* 单次 ADS7828 事务：写命令字后读 2 字节，解包为 12bit 原始码值。静默（不打印）。 */
static esp_err_t ads7828_read(uint8_t ch, uint16_t *raw, int timeout_ms)
{
    if (!s_adc || ch >= INPUT_ADC_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }
    /* 命令字：SD=1 单端 | C2..C0 通道 | PD1=0 PD0=1（外部基准 ON、ADC ON）。
     * 注意 ADS7828 Table II 的通道编码不是二进制序号：C2=ch0、C1=ch2、C0=ch1
     * （如 001→CH2、010→CH4、100→CH1、110→CH5），直接写 ch<<4 会读错通道。 */
    uint8_t code = (uint8_t)(((ch & 0x01u) << 2) | (((ch >> 2) & 0x01u) << 1) | ((ch >> 1) & 0x01u));
    uint8_t cmd = 0x84 | (uint8_t)(code << 4);
    uint8_t buf[2] = {0};
    if (bus_lock((uint32_t)timeout_ms) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit_receive(s_adc, &cmd, 1, buf, sizeof(buf), timeout_ms);
    bus_unlock();
    if (err != ESP_OK) {
        return err;
    }
    *raw = (uint16_t)(((buf[0] & 0x0F) << 8) | buf[1]);
    return ESP_OK;
}

esp_err_t input_read_raw(uint8_t channel, uint16_t *raw)
{
    if (!s_adc || !raw) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(ads7828_read(channel, raw, 100), TAG, "ads7828 read ch%d", channel);
    return ESP_OK;
}

esp_err_t input_read_all(uint16_t raw[INPUT_ADC_CHANNELS])
{
    for (uint8_t ch = 0; ch < INPUT_ADC_CHANNELS; ch++) {
        esp_err_t err = ads7828_read(ch, &raw[ch], 100);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "read ch%d: %s", ch, esp_err_to_name(err));
            return err;
        }
    }
    return ESP_OK;
}

/* 实时路径（4ms 节拍）：只读正在使用的 CH0–5（摇杆×4 + 旋钮×2），CH6–7 预留不采。
 * 实测 @400kHz 每通道 ~280µs：6 通道 ~1.7ms（8 通道 ~2.3ms 会挤占 core 0 留给 UI/IDLE 的时间）。
 * 单事务超时 2ms（容忍 I2C1 等锁/抖动）；通道间总预算 3ms；瞬态 NACK 重试一次。 */
#define INPUT_ADC_FAST_CHANNELS  6
#define INPUT_ADC_TXN_TIMEOUT_MS 2
#define INPUT_ADC_FAST_BUDGET_US 3000

esp_err_t input_read_all_fast(uint16_t raw[INPUT_ADC_CHANNELS])
{
    if (!s_adc) {
        return ESP_ERR_INVALID_STATE;
    }
    int64_t start = esp_timer_get_time();
    for (uint8_t ch = 0; ch < INPUT_ADC_FAST_CHANNELS; ch++) {
        esp_err_t err = ads7828_read(ch, &raw[ch], INPUT_ADC_TXN_TIMEOUT_MS);
        if (err != ESP_OK) {
            err = ads7828_read(ch, &raw[ch], INPUT_ADC_TXN_TIMEOUT_MS); /* 瞬态 NACK 重试一次 */
        }
        if (err != ESP_OK) {
            return err;
        }
        if (ch + 1u < INPUT_ADC_FAST_CHANNELS && esp_timer_get_time() - start >= INPUT_ADC_FAST_BUDGET_US) {
            return ESP_ERR_TIMEOUT;
        }
    }
    return ESP_OK;
}

esp_err_t input_probe_addr(uint8_t addr, bool *ack)
{
    if (s_bus == NULL || ack == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *ack = false;
    if (bus_lock(100) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    *ack = (i2c_master_probe(s_bus, addr, 100) == ESP_OK);
    bus_unlock();
    return ESP_OK;
}

esp_err_t input_probe_devices(bool *ads7828_ack, bool *mpu6050_ack)
{
    bool a0 = false;
    bool a1 = false;
    esp_err_t err0 = input_probe_addr(BOARD_ADS7828_ADDR, &a0);
    esp_err_t err1 = input_probe_addr(BOARD_MPU6050_ADDR, &a1);
    if (ads7828_ack != NULL) {
        *ads7828_ack = a0;
    }
    if (mpu6050_ack != NULL) {
        *mpu6050_ack = a1;
    }
    return (err0 == ESP_OK || err1 == ESP_OK) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t mpu_add_device(void)
{
    if (s_mpu) {
        return ESP_OK;
    }
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_MPU6050_ADDR,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, &s_mpu);
}

esp_err_t input_mpu6050_probe(uint8_t *who_am_i)
{
    if (!s_bus || !who_am_i) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(mpu_add_device(), TAG, "mpu6050 add");
    uint8_t reg = 0x75; /* WHO_AM_I */
    if (bus_lock(100) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit_receive(s_mpu, &reg, 1, who_am_i, 1, 100);
    bus_unlock();
    return err;
}

esp_err_t input_mpu6050_read_accel(int16_t accel[3])
{
    if (!s_bus || !accel) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(mpu_add_device(), TAG, "mpu6050 add");

    if (!s_mpu_woken) {
        uint8_t wake[2] = {0x6B, 0x00}; /* PWR_MGMT_1 = 0：退出睡眠 */
        if (bus_lock(100) != ESP_OK) {
            return ESP_ERR_TIMEOUT;
        }
        esp_err_t werr = i2c_master_transmit(s_mpu, wake, sizeof(wake), 100);
        bus_unlock();
        ESP_RETURN_ON_ERROR(werr, TAG, "mpu wake");
        esp_rom_delay_us(10000);
        s_mpu_woken = true;
    }

    uint8_t reg = 0x3B; /* ACCEL_XOUT_H */
    uint8_t buf[6] = {0};
    if (bus_lock(100) != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit_receive(s_mpu, &reg, 1, buf, sizeof(buf), 100);
    bus_unlock();
    ESP_RETURN_ON_ERROR(err, TAG, "mpu accel");

    accel[0] = (int16_t)((buf[0] << 8) | buf[1]);
    accel[1] = (int16_t)((buf[2] << 8) | buf[3]);
    accel[2] = (int16_t)((buf[4] << 8) | buf[5]);
    return ESP_OK;
}
