#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * IO HAL：TCA9555 ×2（I2C1）+ 直连按键。
 * 提供按键/拨杆原始端口、充电状态位、背光开关；不做按键语义映射（归上层）。
 */

esp_err_t core_io_init(void);

/** 背光开关（TCA9555 #2 P1_0，高 = 开）。 */
esp_err_t io_backlight_set(bool on);

/** 读两个扩展器的输入端口（低字节 = P0，高字节 = P1）。 */
esp_err_t io_read_expanders(uint16_t *tca1_ports, uint16_t *tca2_ports);

/** 读 TCA9555 #2 P1 的充电状态原始位（低有效，见 board.h 位定义）。 */
esp_err_t io_read_charge_status(uint8_t *status_bits);

/** 读直连按键原始电平：bit0 = View，bit1 = Menu，bit2 = Boot（按下 = 0）。 */
esp_err_t io_read_direct_keys(uint8_t *key_bits);

#ifdef __cplusplus
}
#endif
