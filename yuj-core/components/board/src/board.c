#include "board.h"

#include "esp_log.h"

static const char *TAG = "board";

esp_err_t yjc_board_init(void)
{
    ESP_LOGI(TAG, "yuj-core board: ESP32-S3-WROOM-1 N16R8");
    ESP_LOGI(TAG, "LCD SPI%d sck=%d mosi=%d cs=%d dc=%d te=%d %dx%d", BOARD_LCD_SPI_HOST + 1, BOARD_LCD_PIN_SCK,
             BOARD_LCD_PIN_MOSI, BOARD_LCD_PIN_CS, BOARD_LCD_PIN_DC, BOARD_LCD_PIN_TE, BOARD_LCD_H_RES,
             BOARD_LCD_V_RES);
    ESP_LOGI(TAG, "nRF24 SPI%d sck=%d mosi=%d miso=%d cs=%d ce=%d irq=%d", BOARD_NRF_SPI_HOST + 1, BOARD_NRF_PIN_SCK,
             BOARD_NRF_PIN_MOSI, BOARD_NRF_PIN_MISO, BOARD_NRF_PIN_CS, BOARD_NRF_PIN_CE, BOARD_NRF_PIN_IRQ);
    ESP_LOGI(TAG, "I2C0 sda=%d scl=%d | I2C1 sda=%d scl=%d", BOARD_I2C0_PIN_SDA, BOARD_I2C0_PIN_SCL, BOARD_I2C1_PIN_SDA,
             BOARD_I2C1_PIN_SCL);
    ESP_LOGI(TAG, "I2S bclk=%d lrc=%d din=%d | motor=%d rgb=%d bat_adc=%d", BOARD_I2S_PIN_BCLK, BOARD_I2S_PIN_LRC,
             BOARD_I2S_PIN_DIN, BOARD_MOTOR_PIN_PWM, BOARD_RGB_PIN_DIN, BOARD_BAT_PIN_ADC);
    return ESP_OK;
}
