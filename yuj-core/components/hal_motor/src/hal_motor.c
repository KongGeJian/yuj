#include "hal_motor.h"

#include <stdbool.h>

#include "board.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "hal_motor";

#define MOTOR_LEDC_MODE    LEDC_LOW_SPEED_MODE
#define MOTOR_LEDC_TIMER   LEDC_TIMER_0
#define MOTOR_LEDC_CHANNEL LEDC_CHANNEL_0
#define MOTOR_LEDC_RES     LEDC_TIMER_10_BIT
#define MOTOR_LEDC_FREQ    20000
#define MOTOR_DUTY_MAX     ((1U << 10) - 1)

static bool s_inited;

esp_err_t yjc_motor_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    ledc_timer_config_t timer_cfg = {
        .speed_mode = MOTOR_LEDC_MODE,
        .duty_resolution = MOTOR_LEDC_RES,
        .timer_num = MOTOR_LEDC_TIMER,
        .freq_hz = MOTOR_LEDC_FREQ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_cfg), TAG, "ledc timer");

    ledc_channel_config_t ch_cfg = {
        .gpio_num = BOARD_MOTOR_PIN_PWM,
        .speed_mode = MOTOR_LEDC_MODE,
        .channel = MOTOR_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = MOTOR_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch_cfg), TAG, "ledc channel");

    s_inited = true;
    ESP_LOGI(TAG, "motor PWM ready on GPIO%d (%d Hz)", BOARD_MOTOR_PIN_PWM, MOTOR_LEDC_FREQ);
    return ESP_OK;
}

esp_err_t motor_set_speed(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    uint32_t phys;
    if (percent == 0u) {
        phys = 0u;
    } else {
        /* 死区补偿：1–100 映射到 [MOTOR_DEADZONE_PCT, 100] */
        phys = MOTOR_DEADZONE_PCT + (uint32_t)(percent * (100 - MOTOR_DEADZONE_PCT)) / 100u;
    }
    uint32_t duty = (MOTOR_DUTY_MAX * phys) / 100;
    ESP_RETURN_ON_ERROR(ledc_set_duty(MOTOR_LEDC_MODE, MOTOR_LEDC_CHANNEL, duty), TAG, "set duty");
    return ledc_update_duty(MOTOR_LEDC_MODE, MOTOR_LEDC_CHANNEL);
}

esp_err_t motor_pulse_train(uint8_t percent, uint32_t pulse_ms, uint32_t gap_ms, uint32_t count)
{
    if (pulse_ms == 0u || count == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    for (uint32_t i = 0u; i < count; i++) {
        esp_err_t err = motor_set_speed(percent);
        if (err != ESP_OK) {
            (void)motor_set_speed(0u);
            return err;
        }
        vTaskDelay(pdMS_TO_TICKS(pulse_ms));
        (void)motor_set_speed(0u);
        if (i + 1u < count && gap_ms > 0u) {
            vTaskDelay(pdMS_TO_TICKS(gap_ms));
        }
    }
    return ESP_OK;
}
