#pragma once

#include <stdbool.h>
#include <stdint.h>

/** 接收机持久配置：绑定地址/跳频种子 + failsafe 预设，独占 Flash 末页。
 *
 * 调用上下文：仅主循环（非 ISR，不可重入）。save 期间 Flash 忙，CPU 取指停顿
 * 数十 ms（页擦除），会丢失 SysTick 节拍——调用方需容忍短时链路节拍偏差。
 */

typedef struct {
    uint32_t magic;   /* 0x594A5243，用于识别已写过的页 */
    uint16_t version; /* 结构/语义版本，不匹配回默认值 */
    uint16_t failsafe_ms;
    uint8_t addr[5];     /* 绑定地址（= YJ_LINK_ADDR_LEN） */
    uint8_t bound;       /* 1 = 已成功绑定并保存（旧页按 seed 非默认值兼容识别） */
    uint8_t reserved[2]; /* 对齐到半字边界；Flash 按半字编程 */
    uint32_t seed;
    uint16_t failsafe_us[12]; /* 逐通道预设，1000..2000µs */
    uint32_t crc;             /* 前 sizeof(yjr_cfg_t)-4 字节的 CRC32 */
} yjr_cfg_t;

/** 读末页并校验 magic/version/CRC 及 failsafe 范围，成功则拷入 RAM 单例；失败填默认安全值。
 *  返回 true = 页内容有效，false = 已回填默认值。 */
bool yjr_flashcfg_load(void);

/** 将 RAM 单例写入末页；内容未变则不写。
 *  返回 true = 真正写入，false = 内容未变（未写）或擦写失败。 */
bool yjr_flashcfg_save(void);

/** RAM 单例（load 前为零值；调用方应先 load）。 */
yjr_cfg_t *yjr_flashcfg(void);

/** 最近一次 load 是否来自有效 Flash 配置（false = 已回退默认值）。 */
bool yjr_flashcfg_from_flash(void);
