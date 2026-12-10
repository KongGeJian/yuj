#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "yj_protocol.h" /* YJ_CH_COUNT */

typedef struct {
    uint32_t rx_frames;
    uint16_t rx_bad;
    uint8_t last_hop;
    uint8_t channel;  /* 当前工作信道（nRF24 RF_CH） */
    uint8_t lq_up;    /* 本端 1s 收帧率（上行 LQ，0–100） */
    uint32_t hb_tx;   /* 心跳发送成功次数 */
    uint16_t hb_fail; /* 心跳发送失败次数 */
} yjr_link_stat_t;

void yjr_link_init(void);
void yjr_link_poll(void);
void yjr_link_stat(yjr_link_stat_t *out);
void yjr_link_tick_1s(uint32_t now_ms);

/** SysTick 1ms 中断内调用：仅做 failsafe 超时判定并置标志（不碰 SPI/串口）。 */
void yjr_link_tick_1ms(void);

/** 主循环调用：读取并清除“刚进入 failsafe”边沿事件（每次进入只返回一次 true）。 */
bool yjr_link_failsafe_take(void);

/** 当前是否处于 failsafe（链路已建立但超时未收到有效帧）。 */
bool yjr_link_failsafe_active(void);

/** 第 ch 路（1..YJ_CH_COUNT）failsafe 预设，单位 µs；越界返回 1500。 */
uint16_t yjr_link_failsafe_us(unsigned ch);

/** 注入 failsafe 预设；ms 为 0 时保留当前超时值。上电由 flashcfg 注入。 */
void yjr_link_set_failsafe(const uint16_t us[YJ_CH_COUNT], uint16_t ms);
