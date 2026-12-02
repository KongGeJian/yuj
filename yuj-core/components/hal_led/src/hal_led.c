#include "hal_led.h"

#include "board.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_led";

#define LED_RMT_RESOLUTION_HZ (10 * 1000 * 1000) /* 0.1µs/tick */

static rmt_channel_handle_t s_chan;
static rmt_encoder_handle_t s_encoder;

esp_err_t core_led_init(void)
{
    rmt_tx_channel_config_t tx_cfg = {
        .gpio_num = BOARD_RGB_PIN_DIN,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = LED_RMT_RESOLUTION_HZ,
        .mem_block_symbols = 48,
        .trans_queue_depth = 4,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&tx_cfg, &s_chan), TAG, "rmt tx channel");

    /* WS2812B：T0H=0.3µs/T0L=0.9µs，T1H=0.9µs/T1L=0.3µs */
    rmt_bytes_encoder_config_t enc_cfg = {
        .bit0 =
            {
                .level0 = 1,
                .duration0 = 3,
                .level1 = 0,
                .duration1 = 9,
            },
        .bit1 =
            {
                .level0 = 1,
                .duration0 = 9,
                .level1 = 0,
                .duration1 = 3,
            },
        .flags =
            {
                .msb_first = true,
            },
    };
    ESP_RETURN_ON_ERROR(rmt_new_bytes_encoder(&enc_cfg, &s_encoder), TAG, "rmt bytes encoder");
    ESP_RETURN_ON_ERROR(rmt_enable(s_chan), TAG, "rmt enable");

    ESP_LOGI(TAG, "WS2812B ready on GPIO%d", BOARD_RGB_PIN_DIN);
    return ESP_OK;
}

esp_err_t led_set_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_chan || !s_encoder) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t grb[3] = {g, r, b}; /* WS2812B 数据顺序 GRB */
    rmt_transmit_config_t tx_cfg = {.loop_count = 0};
    ESP_RETURN_ON_ERROR(rmt_transmit(s_chan, s_encoder, grb, sizeof(grb), &tx_cfg), TAG, "rmt transmit");
    ESP_RETURN_ON_ERROR(rmt_tx_wait_all_done(s_chan, 100), TAG, "rmt wait done");
    return ESP_OK;
}

esp_err_t led_off(void)
{
    return led_set_rgb(0, 0, 0);
}
