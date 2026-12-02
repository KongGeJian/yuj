#include "hal_input.h"

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_input";

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_adc;

esp_err_t core_input_init(void)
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

esp_err_t input_read_raw(uint8_t channel, uint16_t *raw)
{
    if (!s_adc || channel >= INPUT_ADC_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }
    /* 命令字：SD=1 单端 | C2..C0 通道 | PD1=0 PD0=1（外部基准 ON、ADC ON） */
    uint8_t cmd = 0x84 | ((channel & 0x07) << 4);
    uint8_t buf[2] = {0};
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_adc, &cmd, 1, buf, sizeof(buf), 100), TAG, "ads7828 read ch%d",
                        channel);
    *raw = (uint16_t)(((buf[0] & 0x0F) << 8) | buf[1]);
    return ESP_OK;
}

esp_err_t input_read_all(uint16_t raw[INPUT_ADC_CHANNELS])
{
    for (uint8_t ch = 0; ch < INPUT_ADC_CHANNELS; ch++) {
        ESP_RETURN_ON_ERROR(input_read_raw(ch, &raw[ch]), TAG, "read ch%d", ch);
    }
    return ESP_OK;
}
