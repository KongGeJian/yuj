#pragma once

#include <stdint.h>

typedef struct {
    uint32_t rx_frames;
    uint16_t rx_bad;
    uint8_t last_hop;
    uint8_t lq_up;   /* 本端 1s 收帧率（上行 LQ，0–100） */
    uint8_t lq_down; /* 最近一次心跳回传的下行 LQ */
} yjr_link_stat_t;

void yjr_link_init(void);
void yjr_link_poll(void);
void yjr_link_stat(yjr_link_stat_t *out);
void yjr_link_tick_1s(uint32_t now_ms);
