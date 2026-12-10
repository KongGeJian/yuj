#pragma once

#include <stdint.h>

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
