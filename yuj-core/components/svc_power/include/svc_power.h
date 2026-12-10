#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 电源服务：TCA9555 #2 P1 充电状态 + 电池 ADC。
 * 50ms 轮询、3 次确认；IP LED 1.5s 窗口判闪；电量 100ms 中值 + EMA。
 * 事件走 YJC_EVENT_POWER（状态变化/整百分比变化/低电/严重低电）。
 */

typedef enum {
    YJC_CHARGE_NONE = 0,
    YJC_CHARGE_SLOW,   /* IP2326 慢充：IP LED 亮 */
    YJC_CHARGE_FAST,   /* TP5100 快充：CHRG 低 */
    YJC_CHARGE_FULL,
    YJC_CHARGE_FAULT
} yjc_charge_state_t;

typedef struct {
    yjc_charge_state_t charge;
    uint16_t mv;       /* 电池电压（含单点校准系数，默认 1.0） */
    uint8_t level;     /* 0–100（6.0–8.4V 线性） */
    bool low;          /* ≤6.4V（0.1V 回差） */
    bool critical;     /* ≤6.1V（0.1V 回差） */
    uint32_t seq;
} yjc_power_snapshot_t;

esp_err_t yjc_power_service_init(void);

/** 启动 50ms 任务（优先级 4、core 0、栈 3072）。 */
esp_err_t yjc_power_service_start(void);

/** 拷贝最新快照；未启动返回 false。 */
bool yjc_power_snapshot(yjc_power_snapshot_t *out);

#ifdef __cplusplus
}
#endif
