#pragma once

#include <stdbool.h>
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
void yj_lq_add(yj_lq_t *q, bool ok);
uint8_t yj_lq_pct(const yj_lq_t *q);

#ifdef __cplusplus
}
#endif
