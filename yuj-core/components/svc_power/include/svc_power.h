#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 电源服务：50ms 轮询 TCA9555 #2 P1 充电位 → 判据连续 2s（40 拍）一致才切换状态机；
 * 100ms 采一次电池 → 单点标定 → 5 点中值 + EMA 平滑 → 0–100 电量等级。
 * 充电状态/电量百分比/低电边沿走 YJC_EVENT_POWER，连续值只走快照。
 * power 服务是快照唯一写者，消费方只读。
 *
 * 充电路径判据（pcb.md §2.3.2，连续 2s 稳定，IP LED 需稳定 ≥1.5s 非闪烁）：
 *   FAST = PG 低 && CHRG 低；SLOW = PG 高 && IP LED 稳定低；
 *   NONE = PG 高 && CHRG 高 && IP LED 稳定高；其余 = FAULT。
 * 满电 FULL 与路径解耦：停充态实测电压 ≥8.30V 持续 5s 置位、<8.20V 退出（滞回）。
 * 快充抬压补偿固定 390mV（慢充 0），mv_est 仅用于电量/低电/UI 估算，不参与 FULL。
 *
 * 依赖：共享 I2C1 上的 yjc_io_init() 已由输入服务/启动流程完成；电量 HAL
 * （yjc_power_init）由本服务 init 负责。
 */

typedef enum {
    YJC_CHARGE_NONE = 0,
    YJC_CHARGE_SLOW,
    YJC_CHARGE_FAST,
    YJC_CHARGE_FULL,
    YJC_CHARGE_FAULT
} yjc_charge_state_t;

typedef struct {
    yjc_charge_state_t charge;
    uint16_t mv;        /* 单点标定 + EMA 后的实测电池电压（mV，诊断/校准用） */
    uint16_t mv_est;    /* 扣除充电抬压后的估算静置电压（mV，UI/电量/低电/FULL 用） */
    uint8_t level;      /* 0–100 */
    bool low;           /* ≤6.4V（0.1V 回差） */
    bool critical;      /* ≤6.1V（0.1V 回差） */
    uint8_t raw_status; /* 最近一次 TCA2 P1 原始位（诊断：bit1=CHRG bit2=IP LED bit3=PG） */
    bool chrg_low;      /* TP5100 CHRG 有效（低） */
    bool ip_led_low;    /* IP2326 LED 亮（低） */
    bool pg_low;        /* CH224K PG 有效（低） */
    uint32_t seq;
} yjc_power_snapshot_t;

/** 初始化电量 HAL 与服务状态，可重复调用无副作用。 */
esp_err_t yjc_power_service_init(void);

/** 创建 50ms 电源任务（优先级 4、core 0、栈 3072）。 */
esp_err_t yjc_power_service_start(void);

/** 拷贝最新快照；服务未启动返回 false。 */
bool yjc_power_snapshot(yjc_power_snapshot_t *out);

/** 电池电压单点标定系数（Q16，1.0 = 65536）；默认 67160（1.02478）。 */
#define YJC_POWER_BAT_CAL_DEFAULT_Q16 67160
int32_t yjc_power_bat_cal_get(void);
/** 当前系数是否来自 NVS（true=已校准，false=默认系数）。 */
bool yjc_power_bat_cal_is_saved(void);

/** 设置并持久化单点标定系数（NVS cfg/bat_cal）；越界返回 ESP_ERR_INVALID_ARG。 */
esp_err_t yjc_power_bat_cal_set(int32_t q16);

#ifdef __cplusplus
}
#endif
