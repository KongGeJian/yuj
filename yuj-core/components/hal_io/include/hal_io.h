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

esp_err_t yjc_io_init(void);

/** 背光开关（TCA9555 #2 P1_0，高 = 开）。 */
esp_err_t io_backlight_set(bool on);

/** 读两个扩展器的输入端口（低字节 = P0，高字节 = P1；任一指针可为 NULL）。 */
esp_err_t io_read_expanders(uint16_t *tca1_ports, uint16_t *tca2_ports);

/** 实时路径版本：1ms 事务超时、失败静默（不打日志），任一指针可为 NULL。 */
esp_err_t io_read_expanders_fast(uint16_t *tca1_ports, uint16_t *tca2_ports);

/** 读 TCA9555 #2 P1 的充电状态原始位（低有效，见 board.h 位定义）。 */
esp_err_t io_read_charge_status(uint8_t *status_bits);

/** 实时路径版本：1ms 超时、失败静默。 */
esp_err_t io_read_charge_status_fast(uint8_t *status_bits);

/** 读直连按键状态：bit0 = View，bit1 = Menu，bit2 = Boot（**按下 = 1**，HAL 内已取反）。 */
esp_err_t io_read_direct_keys(uint8_t *key_bits);

/** I2C1 地址探测（只做 ACK，不读写寄存器）；总线未初始化返回错误。 */
esp_err_t io_probe_addr(uint8_t addr, bool *ack);

/** 探测 I2C1 上的板级器件（TCA9555 #1/#2，地址见 board.h）；只做 ACK，指针可 NULL。 */
esp_err_t io_probe_devices(bool *tca1_ack, bool *tca2_ack);

/** 充电状态位语义化视图（低有效位已在 HAL 内取反，bit 位置归属 board.h）。 */
typedef struct {
    uint8_t raw;     /* TCA9555 #2 P1 原始位（诊断用） */
    bool chrg_low;   /* TP5100 CHRG 有效（低） */
    bool ip_led_low; /* IP2326 LED 有效（亮，低） */
    bool pg_low;     /* CH224K PG 有效（低） */
} io_charge_bits_t;

/** 读充电状态并解析为语义位。 */
esp_err_t io_read_charge_bits(io_charge_bits_t *out);

#ifdef __cplusplus
}
#endif
