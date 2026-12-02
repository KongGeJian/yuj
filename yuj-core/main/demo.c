#include "demo.h"

#include <stdio.h>

#include "hal_audio.h"
#include "hal_display.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_input.h"
#include "hal_io.h"
#include "hal_led.h"
#include "hal_motor.h"
#include "hal_power.h"
#include "hal_radio.h"
#include "svc_storage.h"

static const char *TAG = "demo";

#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

static int s_pass;
static int s_fail;

static void report(const char *name, esp_err_t err)
{
    if (err == ESP_OK) {
        s_pass++;
        ESP_LOGI(TAG, "[PASS] %s", name);
    } else {
        s_fail++;
        ESP_LOGE(TAG, "[FAIL] %s: %s", name, esp_err_to_name(err));
    }
}

static esp_err_t demo_storage(void)
{
    return storage_self_test();
}

static esp_err_t demo_io(bool *io_ready)
{
    esp_err_t err = core_io_init();
    if (err != ESP_OK) {
        return err;
    }
    *io_ready = true;

    uint16_t tca1 = 0;
    uint16_t tca2 = 0;
    uint8_t keys = 0;
    uint8_t chg = 0;
    ESP_RETURN_ON_ERROR(io_read_expanders(&tca1, &tca2), TAG, "read expanders");
    ESP_RETURN_ON_ERROR(io_read_direct_keys(&keys), TAG, "read keys");
    ESP_RETURN_ON_ERROR(io_read_charge_status(&chg), TAG, "read charge status");
    ESP_LOGI(TAG, "TCA1=0x%04X TCA2=0x%04X keys=0x%02X chg(P1)=0x%02X", tca1, tca2, keys, chg);
    return ESP_OK;
}

static esp_err_t demo_rgb(void)
{
    ESP_RETURN_ON_ERROR(core_led_init(), TAG, "led init");
    const struct {
        uint8_t r, g, b;
        const char *name;
    } seq[] = {
        {40, 0, 0, "red"},
        {0, 40, 0, "green"},
        {0, 0, 40, "blue"},
        {40, 40, 40, "white"},
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        ESP_LOGI(TAG, "RGB %s", seq[i].name);
        ESP_RETURN_ON_ERROR(led_set_rgb(seq[i].r, seq[i].g, seq[i].b), TAG, "set rgb");
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return led_off();
}

static esp_err_t demo_lcd(bool io_ready)
{
    ESP_RETURN_ON_ERROR(core_display_init(), TAG, "display init");
    if (io_ready) {
        ESP_RETURN_ON_ERROR(io_backlight_set(true), TAG, "backlight on");
    }
    const uint16_t colors[] = {RGB565(255, 0, 0), RGB565(0, 255, 0), RGB565(0, 0, 255), RGB565(255, 255, 255)};
    const char *names[] = {"red", "green", "blue", "white"};
    for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        ESP_LOGI(TAG, "LCD fill %s", names[i]);
        ESP_RETURN_ON_ERROR(display_fill(colors[i]), TAG, "fill");
        vTaskDelay(pdMS_TO_TICKS(400));
    }
    return display_color_bars();
}

static esp_err_t demo_audio(void)
{
    ESP_RETURN_ON_ERROR(core_audio_init(), TAG, "audio init");
    return audio_melody();
}

static esp_err_t demo_motor(void)
{
    ESP_RETURN_ON_ERROR(core_motor_init(), TAG, "motor init");
    ESP_LOGI(TAG, "motor 30%%");
    ESP_RETURN_ON_ERROR(motor_set_speed(30), TAG, "speed 30");
    vTaskDelay(pdMS_TO_TICKS(800));
    ESP_LOGI(TAG, "motor 60%%");
    ESP_RETURN_ON_ERROR(motor_set_speed(60), TAG, "speed 60");
    vTaskDelay(pdMS_TO_TICKS(800));
    ESP_LOGI(TAG, "motor off");
    return motor_set_speed(0);
}

static esp_err_t demo_power(void)
{
    ESP_RETURN_ON_ERROR(core_power_init(), TAG, "power init");
    int min_mv = 100000;
    int max_mv = 0;
    for (int i = 0; i < 5; i++) {
        int raw = 0;
        int mv = 0;
        ESP_RETURN_ON_ERROR(power_read_battery_raw(&raw), TAG, "battery raw");
        ESP_RETURN_ON_ERROR(power_read_battery_mv(&mv), TAG, "battery mv");
        ESP_LOGI(TAG, "battery[%d] raw=%d mv=%d", i, raw, mv);
        if (mv < min_mv) {
            min_mv = mv;
        }
        if (mv > max_mv) {
            max_mv = mv;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    ESP_LOGI(TAG, "battery range %d–%d mV", min_mv, max_mv);
    return ESP_OK;
}

static esp_err_t demo_input(void)
{
    ESP_RETURN_ON_ERROR(core_input_init(), TAG, "input init");
    uint16_t raw[INPUT_ADC_CHANNELS] = {0};
    ESP_RETURN_ON_ERROR(input_read_all(raw), TAG, "read all");
    ESP_LOGI(TAG, "ADS7828 CH0-7: %u %u %u %u %u %u %u %u", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6],
             raw[7]);
    return ESP_OK;
}

static esp_err_t demo_radio(void)
{
    ESP_RETURN_ON_ERROR(core_radio_init(), TAG, "radio init");
    uint8_t status = 0;
    uint8_t config = 0;
    esp_err_t err = radio_selftest(&status, &config);
    ESP_LOGI(TAG, "nRF24 STATUS=0x%02X CONFIG=0x%02X", status, config);
    return err;
}

void core_demo_run(void)
{
    ESP_LOGI(TAG, "======== yuj-core bring-up demo ========");

    bool io_ready = false;

    /* 单项失败不中断：首件 bring-up 需要一次看到全部模块状态 */
    report("svc_storage (NVS)", demo_storage());
    report("hal_io (TCA9555 + keys)", demo_io(&io_ready));
    report("hal_led (WS2812)", demo_rgb());
    report("hal_display (ST7789)", demo_lcd(io_ready));
    report("hal_audio (MAX98357A)", demo_audio());
    report("hal_motor (LEDC)", demo_motor());
    report("hal_power (battery ADC)", demo_power());
    report("hal_input (ADS7828)", demo_input());
    report("hal_radio (nRF24)", demo_radio());

    ESP_LOGI(TAG, "======== demo done: %d pass, %d fail ========", s_pass, s_fail);

    int iter = 0;
    while (true) {
        int raw = 0;
        int mv = 0;
        uint16_t tca1 = 0;
        uint16_t tca2 = 0;
        uint8_t keys = 0;
        uint8_t chg = 0;
        power_read_battery_raw(&raw);
        power_read_battery_mv(&mv);
        io_read_expanders(&tca1, &tca2);
        io_read_direct_keys(&keys);
        io_read_charge_status(&chg);
        ESP_LOGI(TAG, "loop: bat=%dmV(raw %d) TCA1=0x%04X TCA2=0x%04X keys=0x%02X chg=0x%02X", mv, raw, tca1, tca2,
                 keys, chg);

        /* 心跳：绿灯慢闪 */
        if (iter % 5 == 0) {
            led_set_rgb(0, 16, 0);
        } else {
            led_off();
        }
        iter++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
