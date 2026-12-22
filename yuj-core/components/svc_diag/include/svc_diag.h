#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 诊断服务：设备检查页的只读探测/校准采集，不拥有外设状态，不改变正常业务配置。
 * I2C/SPI 访问复用现有 HAL 总线与驱动锁；UI 不直接 include HAL。
 */

typedef struct {
    bool i2c0_ok; /* I2C0 总线已初始化且探测完成 */
    bool ads7828_ack;
    bool mpu6050_ack;
    bool i2c1_ok; /* I2C1 总线已初始化且探测完成 */
    bool tca1_ack;
    bool tca2_ack;
} yjc_diag_i2c_t;

/** 探测两路 I2C 上的固定设备地址（ADS7828/MPU6050、TCA1/TCA2），只做 ACK。 */
esp_err_t yjc_diag_i2c_probe(yjc_diag_i2c_t *out);

/** 读 MPU6050 WHO_AM_I 与三轴加速度原始值（不修改控制路径，仅用于检查）。 */
esp_err_t yjc_diag_mpu_read(uint8_t *who_am_i, int16_t accel[3]);

/** 读 nRF24 STATUS/CONFIG 寄存器，验证 SPI 通路。 */
esp_err_t yjc_diag_radio_probe(uint8_t *status, uint8_t *config);

/** NVS 只读检查（meta/schema 可读）；不写 NVS。 */
esp_err_t yjc_diag_nvs_read_check(void);

/** NVS 写读校验（测试命名空间 selftest，不碰模型/设置）。 */
esp_err_t yjc_diag_nvs_test(void);

/** 读取 MPU6050 已保存的零偏（无记录时 valid=false，off 清零）。 */
esp_err_t yjc_diag_mpu_cal_load(int16_t off[3], bool *valid);

/** 静置采样求 MPU6050 三轴零偏（仅返回 RAM 结果，不写 NVS）。 */
esp_err_t yjc_diag_mpu_cal_sample(int16_t off[3]);

/** 保存 MPU6050 零偏到 NVS cfg/mpu_cal。 */
esp_err_t yjc_diag_mpu_cal_save(const int16_t off[3]);

/** 采样并立即写入 NVS（兼容旧调用）。 */
esp_err_t yjc_diag_mpu_cal_capture(int16_t off[3]);

#ifdef __cplusplus
}
#endif
