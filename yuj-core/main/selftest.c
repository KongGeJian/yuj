#include "selftest.h"

#include <stdarg.h>
#include <stdio.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_audio.h"
#include "hal_display.h"
#include "hal_input.h"
#include "hal_io.h"
#include "hal_led.h"
#include "hal_motor.h"
#include "hal_power.h"
#include "hal_radio.h"
#include "svc_storage.h"

static const char *TAG = "selftest";

#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define ST_MAX 16

typedef struct {
    const char *name;
    esp_err_t err;
    char detail[64];
} st_item_t;

static st_item_t s_items[ST_MAX];
static int s_count;
static int s_pass;
static int s_fail;

static void st_record(const char *name, esp_err_t err, const char *fmt, ...)
{
    if (s_count >= ST_MAX) {
        return;
    }
    st_item_t *it = &s_items[s_count++];
    it->name = name;
    it->err = err;
    it->detail[0] = '\0';
    if (fmt != NULL) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(it->detail, sizeof(it->detail), fmt, ap);
        va_end(ap);
    }
    if (err == ESP_OK) {
        s_pass++;
    } else {
        s_fail++;
    }
}

static void st_print_results(void)
{
    printf("\r\n======== yuj-core bring-up self-test ========\r\n");
    for (int i = 0; i < s_count; i++) {
        const st_item_t *it = &s_items[i];
        printf("[%2d/%2d] %-22s %s%s%s\r\n", i + 1, s_count, it->name, it->err == ESP_OK ? "PASS" : "FAIL",
               (it->err != ESP_OK) ? "  " : "", (it->detail[0] != '\0') ? it->detail : "");
    }
    printf("---------------------------------------------\r\n");
    printf("SUMMARY: %d pass, %d fail\r\n", s_pass, s_fail);
    if (s_fail > 0) {
        printf("FAILED:");
        for (int i = 0; i < s_count; i++) {
            if (s_items[i].err != ESP_OK) {
                printf(" %s", s_items[i].name);
            }
        }
        printf("\r\n");
    }
    printf("=============================================\r\n");
}

static void check_storage(void)
{
    st_record("NVS", storage_self_test(), NULL);
}

static void check_io(bool *io_ok)
{
    esp_err_t err = yjc_io_init();
    if (err != ESP_OK) {
        st_record("TCA9555 x2", err, NULL);
        *io_ok = false;
        return;
    }
    *io_ok = true;
    uint16_t tca1 = 0;
    uint16_t tca2 = 0;
    err = io_read_expanders(&tca1, &tca2);
    st_record("TCA9555 x2", err, "TCA1=0x%04X TCA2=0x%04X", tca1, tca2);

    uint8_t keys = 0;
    err = io_read_direct_keys(&keys);
    st_record("Direct keys", err, "bits=0x%02X", keys);

    uint8_t chg = 0;
    err = io_read_charge_status(&chg);
    st_record("Charge status", err, "P1=0x%02X", chg);
}

static void check_led(void)
{
    esp_err_t err = yjc_led_init();
    if (err != ESP_OK) {
        st_record("WS2812", err, NULL);
        return;
    }
    static const struct {
        uint8_t r, g, b;
    } seq[] = {{200, 0, 0}, {0, 200, 0}, {0, 0, 200}, {200, 200, 200}};
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        err = led_set_rgb(seq[i].r, seq[i].g, seq[i].b);
        if (err != ESP_OK) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    (void)led_off();
    st_record("WS2812", err, "R/G/B/W");
}

static void check_display(bool io_ok)
{
    esp_err_t err = yjc_display_init();
    if (err != ESP_OK) {
        st_record("ST7789", err, NULL);
        return;
    }
    if (io_ok) {
        (void)io_backlight_set(true);
    }
    const uint16_t colors[] = {RGB565(255, 0, 0), RGB565(0, 255, 0), RGB565(0, 0, 255), RGB565(255, 255, 255)};
    for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        err = display_fill(colors[i]);
        if (err != ESP_OK) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    if (err == ESP_OK) {
        err = display_color_bars();
    }
    st_record("ST7789", err, "fill+color bars");
}

static void check_audio(void)
{
    esp_err_t err = yjc_audio_init();
    if (err == ESP_OK) {
        err = audio_melody();
    }
    st_record("MAX98357A", err, "melody");
}

static void check_motor(void)
{
    esp_err_t err = yjc_motor_init();
    if (err != ESP_OK) {
        st_record("Motor PWM", err, NULL);
        return;
    }
    (void)motor_set_speed(30);
    vTaskDelay(pdMS_TO_TICKS(500));
    (void)motor_set_speed(60);
    vTaskDelay(pdMS_TO_TICKS(500));
    (void)motor_set_speed(0);
    st_record("Motor PWM", ESP_OK, "ramp 30/60%");
}

static void check_power(void)
{
    esp_err_t err = yjc_power_init();
    if (err != ESP_OK) {
        st_record("Battery ADC", err, NULL);
        return;
    }
    int min_mv = 100000;
    int max_mv = 0;
    for (int i = 0; i < 5; i++) {
        int mv = 0;
        err = power_read_battery_mv(&mv);
        if (err != ESP_OK) {
            break;
        }
        if (mv < min_mv) {
            min_mv = mv;
        }
        if (mv > max_mv) {
            max_mv = mv;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    st_record("Battery ADC", err, "%d-%d mV", min_mv, max_mv);
}

static void check_input(void)
{
    esp_err_t err = yjc_input_init();
    static uint16_t adc[INPUT_ADC_CHANNELS];
    if (err == ESP_OK) {
        err = input_read_all(adc);
    }
    st_record("ADS7828", err, "CH0-7: %u %u %u %u %u %u %u %u", adc[0], adc[1], adc[2], adc[3], adc[4], adc[5],
              adc[6], adc[7]);
}

static void check_mpu(void)
{
    uint8_t who = 0;
    esp_err_t err = input_mpu6050_probe(&who);
    int16_t accel[3] = {0};
    if (err == ESP_OK) {
        err = input_mpu6050_read_accel(accel);
    }
    st_record("MPU6050", err, "WHO=0x%02X XYZ=%d/%d/%d", who, accel[0], accel[1], accel[2]);
}

static void check_radio(void)
{
    esp_err_t err = yjc_radio_init();
    uint8_t status = 0;
    uint8_t config = 0;
    if (err == ESP_OK) {
        err = radio_selftest(&status, &config);
    }
    st_record("nRF24 SPI", err, "STATUS=0x%02X CONFIG=0x%02X", status, config);
}

void yjc_selftest_run(void)
{
    ESP_LOGW(TAG, "======== bring-up self-test mode ========");
    printf("\r\nyuj-core self-test, build %s %s\r\n", __DATE__, __TIME__);

    bool io_ok = false;
    check_storage();
    check_io(&io_ok);
    check_led();
    check_display(io_ok);
    check_audio();
    check_motor();
    check_power();
    check_input();
    check_mpu();
    check_radio();
    st_print_results();

    ESP_LOGI(TAG, "inputs: CH0/1=左摇杆 LX/LY, CH2/3=右摇杆 RX/RY, CH4/5=旋钮 LD/RD, CH6/7 预留");

    int iter = 0;
    static const uint16_t lcd_seq[] = {RGB565(64, 0, 0), RGB565(0, 64, 0), RGB565(0, 0, 64), RGB565(64, 64, 64)};
    for (;;) {
        int raw = 0;
        int mv = 0;
        uint16_t tca1 = 0;
        uint16_t tca2 = 0;
        uint8_t keys = 0;
        uint8_t chg = 0;
        (void)power_read_battery_raw(&raw);
        (void)power_read_battery_mv(&mv);
        (void)io_read_expanders(&tca1, &tca2);
        (void)io_read_direct_keys(&keys);
        (void)io_read_charge_status(&chg);
        ESP_LOGI(TAG, "loop: bat=%dmV(raw %d) TCA1=0x%04X TCA2=0x%04X keys=0x%02X chg=0x%02X", mv, raw, tca1,
                 tca2, keys, chg);

        uint16_t adc[INPUT_ADC_CHANNELS] = {0};
        if (input_read_all(adc) == ESP_OK) {
            ESP_LOGI(TAG, "input: LX=%u LY=%u RX=%u RY=%u LD=%u RD=%u CH6=%u CH7=%u", adc[0], adc[1], adc[2],
                     adc[3], adc[4], adc[5], adc[6], adc[7]);
        }
        ESP_LOGI(TAG, "charge: CHRG=%s IP_LED=%s PG=%s",
                 (chg & (1U << BOARD_TCA2_P1_TP5100_CHRG)) ? "高" : "低(快充)",
                 (chg & (1U << BOARD_TCA2_P1_IP2326_LED)) ? "高" : "低(慢充)",
                 (chg & (1U << BOARD_TCA2_P1_CH224_PG)) ? "高" : "低(PD成功)");

        if (iter % 3 == 0) {
            (void)display_fill(lcd_seq[(iter / 3) % (sizeof(lcd_seq) / sizeof(lcd_seq[0]))]);
        }
        if (iter % 12 == 6) {
            (void)display_color_bars();
        }
        if (iter % 5 == 0) {
            (void)led_set_rgb(0, 64, 0);
        } else {
            (void)led_off();
        }
        iter++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
