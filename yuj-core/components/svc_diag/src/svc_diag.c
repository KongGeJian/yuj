#include "svc_diag.h"

#include <string.h>

#include "board.h"
#include "hal_input.h"
#include "hal_io.h"
#include "hal_radio.h"
#include "nvs.h"
#include "svc_storage.h"

#define MPU_CAL_SAMPLES 16

esp_err_t yjc_diag_i2c_probe(yjc_diag_i2c_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    esp_err_t err0 = input_probe_addr(BOARD_ADS7828_ADDR, &out->ads7828_ack);
    esp_err_t err1 = input_probe_addr(BOARD_MPU6050_ADDR, &out->mpu6050_ack);
    out->i2c0_ok = (err0 == ESP_OK || err1 == ESP_OK);

    esp_err_t err2 = io_probe_addr(BOARD_TCA1_ADDR, &out->tca1_ack);
    esp_err_t err3 = io_probe_addr(BOARD_TCA2_ADDR, &out->tca2_ack);
    out->i2c1_ok = (err2 == ESP_OK || err3 == ESP_OK);

    return (out->i2c0_ok || out->i2c1_ok) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t yjc_diag_mpu_read(uint8_t *who_am_i, int16_t accel[3])
{
    uint8_t who = 0;
    esp_err_t err = input_mpu6050_probe(&who);
    if (err == ESP_OK && accel != NULL) {
        err = input_mpu6050_read_accel(accel);
    }
    if (who_am_i != NULL) {
        *who_am_i = who;
    }
    return err;
}

esp_err_t yjc_diag_radio_probe(uint8_t *status, uint8_t *config)
{
    uint8_t st = 0;
    uint8_t cfg = 0;
    esp_err_t err = radio_selftest(&st, &cfg);
    if (status != NULL) {
        *status = st;
    }
    if (config != NULL) {
        *config = cfg;
    }
    return err;
}

esp_err_t yjc_diag_nvs_read_check(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_META, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }
    uint32_t ver = 0;
    err = nvs_get_u32(h, YJC_NVS_KEY_SCHEMA, &ver);
    nvs_close(h);
    return err;
}

esp_err_t yjc_diag_nvs_test(void)
{
    return storage_self_test();
}

esp_err_t yjc_diag_mpu_cal_load(int16_t off[3], bool *valid)
{
    if (off == NULL || valid == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(off, 0, sizeof(int16_t) * 3);
    *valid = false;
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_CFG, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }
    int16_t v[3] = {0};
    size_t len = sizeof(v);
    err = nvs_get_blob(h, YJC_NVS_KEY_MPU_CAL, v, &len);
    nvs_close(h);
    if (err == ESP_OK && len == sizeof(v)) {
        memcpy(off, v, sizeof(v));
        *valid = true;
    } else {
        err = ESP_OK;
    }
    return err;
}

esp_err_t yjc_diag_mpu_cal_sample(int16_t off[3])
{
    if (off == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    int32_t acc[3] = {0, 0, 0};
    for (int i = 0; i < MPU_CAL_SAMPLES; i++) {
        int16_t raw[3] = {0};
        esp_err_t err = input_mpu6050_read_accel(raw);
        if (err != ESP_OK) {
            return err;
        }
        for (int j = 0; j < 3; j++) {
            acc[j] += raw[j];
        }
    }
    for (int j = 0; j < 3; j++) {
        int32_t avg = acc[j] / MPU_CAL_SAMPLES;
        if (avg > INT16_MAX) {
            avg = INT16_MAX;
        } else if (avg < INT16_MIN) {
            avg = INT16_MIN;
        }
        off[j] = (int16_t)avg;
    }
    return ESP_OK;
}

esp_err_t yjc_diag_mpu_cal_save(const int16_t off[3])
{
    if (off == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, YJC_NVS_KEY_MPU_CAL, off, sizeof(int16_t) * 3);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t yjc_diag_mpu_cal_capture(int16_t off[3])
{
    esp_err_t err = yjc_diag_mpu_cal_sample(off);
    if (err != ESP_OK) {
        return err;
    }
    return yjc_diag_mpu_cal_save(off);
}
