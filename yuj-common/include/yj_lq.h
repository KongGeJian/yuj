#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YJ_LQ_WINDOW 250 /* 1s @250Hz */

typedef struct {
    uint16_t frames;   /* 当前窗口已计帧数 */
    uint16_t rx;       /* 当前窗口实收帧数 */
    uint8_t last_pct;  /* 上一完整窗口百分比 */
} yj_lq_t;

void yj_lq_reset(yj_lq_t *q);

/**
 * 每「应收」一帧调用一次：收到置 ok=true，丢失置 ok=false。
 * 只在收到时调用会永远得到 100%——必须把漏帧也计入（ok=false），
 * 否则分母不增长，LQ 失去意义。
 */
void yj_lq_add(yj_lq_t *q, bool ok);

/**
 * 返回上一完整窗口（YJ_LQ_WINDOW 帧，约 1s）的四舍五入百分比。
 * 首次完整窗口结算前返回 0（即 yj_lq_reset 后约 1s 内），
 * 消费方不得把该值当作全损展示。
 */
uint8_t yj_lq_pct(const yj_lq_t *q);

#ifdef __cplusplus
}
#endif
