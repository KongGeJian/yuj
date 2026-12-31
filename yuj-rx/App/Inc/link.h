#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "yj_link.h"
#include "yj_protocol.h" /* YJ_CH_COUNT */

typedef struct {
    uint32_t rx_frames;
    uint16_t rx_bad;
    uint8_t last_hop;
    uint8_t channel;           /* 当前工作信道（nRF24 RF_CH） */
    uint8_t lq_up;             /* 本端 1s 收帧率（上行 LQ，0–100） */
    uint32_t hb_tx;            /* 心跳发送成功次数 */
    uint16_t hb_bad;           /* 心跳发送失败次数 */
    uint16_t cfg_fail;         /* CFG 预设变更但 Flash 擦写失败次数 */
    yj_link_bind_state_t bind; /* 绑定状态（共享枚举） */
} yjr_link_stat_t;

void yjr_link_init(void);

/** 解除绑定：清除 Flash 中的 bound/地址/种子并回到未绑定/INIT 状态（保留 failsafe 预设）。 */
void yjr_link_unbind(void);

/** 应用 flashcfg 中的绑定地址/种子：重配射频（hop0 信道 + RX_PW）、清同步/failsafe 状态、
 *  关 PWM 输出门控（INIT 行为）、布防 hop0。上电（未绑定）或绑定成功后调用。 */
void yjr_link_apply_cfg(void);

/** 进入绑定模式：切到绑定信道/绑定地址并进入 PRX 监听。返回是否成功进入。 */
bool yjr_bind_enter(void);

/** 绑定模式专用（主循环调用，非绑定模式直接 false）：收到 BIND REQUEST 时保存地址/种子、
 *  回 ACCEPT；ACCEPT 发送失败则留在绑定模式等 core 重发。成功后保持约 500ms 宽限窗
 *  应答重复 REQUEST（重发 ACCEPT、顺延窗口），窗口结束应用配置退出绑定。
 *  30s 无 REQUEST 自动退出（回正常链路，沿用 flashcfg 现有绑定）。 */
bool yjr_bind_poll(void);

/** 当前是否处于绑定模式。 */
bool yjr_bind_active(void);

void yjr_link_poll(void);
void yjr_link_stat(yjr_link_stat_t *out);
void yjr_link_tick_1s(uint32_t now_ms);

/** SysTick 1ms 中断内调用：仅做 failsafe 超时判定并置标志（不碰 SPI/串口）。 */
void yjr_link_tick_1ms(void);

/** 主循环调用：读取并清除“刚进入 failsafe”边沿事件（每次进入只返回一次 true）。 */
bool yjr_link_failsafe_take(void);

/** 当前是否处于 failsafe（链路已建立但超时未收到有效帧）。 */
bool yjr_link_failsafe_active(void);

/** 本端判定链路在线：已收到过有效帧且 1s 内仍有有效帧（与 core up 判定同口径）。 */
bool yjr_link_up(void);

/** 第 ch 路（1..YJ_CH_COUNT）failsafe 预设，单位 µs；越界返回 1500。 */
uint16_t yjr_link_failsafe_us(unsigned ch);

/** 注入 failsafe 预设；ms 为 0 时保留当前超时值。上电由 flashcfg 注入。 */
void yjr_link_set_failsafe(const uint16_t us[YJ_CH_COUNT], uint16_t ms);
