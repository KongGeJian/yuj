#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YJ_HOP_BASE 2    /* nRF24 信道 2（2.402GHz） */
#define YJ_HOP_COUNT 120 /* 2..121 */

/**
 * 跳频纯函数：同一 (seed, hop) 两端结果逐 bit 一致。
 * 禁随机数/全局状态——契约见 docs/protocol.md §3。
 */
uint8_t yj_hop_channel(uint32_t seed, uint8_t hop);

#ifdef __cplusplus
}
#endif
