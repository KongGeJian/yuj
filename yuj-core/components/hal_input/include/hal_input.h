#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 采样 HAL：ADS7828（I2C0，0x48，外部 REF = 3.3V 摇杆轨，比率测量）。
 * CH0–3 摇杆、CH4–5 旋钮、CH6–7 模拟扳机预留；本 HAL 只出芯片通道原始码值。
 * 物理轴向（CH→摇杆横纵）与方向极性在 svc_input 的轴映射表统一处理。
 */

#define INPUT_ADC_CHANNELS 8

esp_err_t yjc_input_init(void);

/** 读单通道原始码值（12bit，CH0–7）。 */
esp_err_t input_read_raw(uint8_t channel, uint16_t *raw);

/** 读全部 8 通道。非实时路径：100ms 超时且失败打日志；实时任务用 input_read_all_fast。 */
esp_err_t input_read_all(uint16_t raw[INPUT_ADC_CHANNELS]);

/**
 * 静默快速读全部 8 通道（实时任务用）：1ms/事务，总预算 2ms；静默；
 * 超预算返回超时（调用方保留旧值并置 STALE），失败即停。错误由调用方按需处理。
 */
esp_err_t input_read_all_fast(uint16_t raw[INPUT_ADC_CHANNELS]);

/**
 * 探测 MPU6050（I2C0 0x68）：读 WHO_AM_I（0x75），只验证 ACK。
 * 注意：新批次芯片 WHO_AM_I 可能不是 0x68，调用方不得据此判失败。
 */
esp_err_t input_mpu6050_probe(uint8_t *who_am_i);

/** 唤醒 MPU6050 并读三轴加速度原始值（默认 ±2g 量程）。 */
esp_err_t input_mpu6050_read_accel(int16_t accel[3]);

/** I2C0 地址探测（只做 ACK，不读写寄存器）；总线未初始化返回错误。 */
esp_err_t input_probe_addr(uint8_t addr, bool *ack);

/** 探测 I2C0 上的板级器件（ADS7828 / MPU6050，地址见 board.h）；只做 ACK，指针可 NULL。 */
esp_err_t input_probe_devices(bool *ads7828_ack, bool *mpu6050_ack);

#ifdef __cplusplus
}
#endif
