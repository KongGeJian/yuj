#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 输入服务：4ms 轮询采样 → 去抖 → 拨杆解码 → 轴归一 → 快照（双缓冲 + seq）。
 * 按键边沿走 YJC_EVENT_INPUT 事件（DOWN / LONG / UP），连续值只走快照。
 * input 是唯一写者，消费方只读。
 */

#define YJC_KEY_COUNT 14
#define YJC_AXIS_COUNT 6
#define YJC_SWITCH_COUNT 4
#define YJC_CH_COUNT 12

/* YJC_EVENT_INPUT 自定义事件：I2C 连续失败 ≥3 拍（payload 空）。 */
#define YJC_INPUT_FAULT 10

typedef enum {
    YJC_KEY_UP_ID = 0,
    YJC_KEY_DOWN_ID,
    YJC_KEY_LEFT_ID,
    YJC_KEY_RIGHT_ID,
    YJC_KEY_X_ID,
    YJC_KEY_Y_ID,
    YJC_KEY_A_ID,
    YJC_KEY_B_ID,
    YJC_KEY_L1_ID,
    YJC_KEY_L2_ID,
    YJC_KEY_R1_ID,
    YJC_KEY_R2_ID,
    YJC_KEY_VIEW_ID,
    YJC_KEY_MENU_ID
} yjc_key_id_t;

typedef enum {
    YJC_AXIS_LX = 0,
    YJC_AXIS_LY,
    YJC_AXIS_RX,
    YJC_AXIS_RY,
    YJC_AXIS_KNOB_L,
    YJC_AXIS_KNOB_R
} yjc_axis_id_t;

typedef struct {
    bool down;
    bool long_fired;
    uint32_t held_ms;
} yjc_key_state_t;

typedef struct {
    yjc_key_state_t keys[YJC_KEY_COUNT];
    int8_t switches[YJC_SWITCH_COUNT]; /* -1/0/+1 */
    int16_t axes[YJC_AXIS_COUNT];      /* -1000..+1000（已校准/映射前） */
    uint32_t seq;
    uint32_t ts_ms;
} yjc_input_snapshot_t;

/** 初始化所属 HAL（ADS7828 + TCA9555/直连键），可重复调用无副作用。 */
esp_err_t yjc_input_service_init(void);

/** 创建 4ms 采样任务（优先级 20、core 1、栈 4096）。 */
esp_err_t yjc_input_service_start(void);

/** 拷贝最新快照；服务未启动返回 false。 */
bool yjc_input_snapshot(yjc_input_snapshot_t *out);

/** 同 snapshot（兼容命名）。 */
bool yjc_input_get_snapshot(yjc_input_snapshot_t *out);

/** 单轴当前值（-1000..+1000）；越界 id 返回 0。 */
int16_t yjc_input_axis(uint8_t id);

/** 单拨杆当前档位（-1/0/+1）；越界 idx 返回 0。 */
int8_t yjc_input_switch(uint8_t idx);

/** 取单键状态；越界 id 或 out 为空返回 false。 */
bool yjc_input_key(uint8_t id, yjc_key_state_t *out);

/** I2C 连续失败 ≥3 拍 → false（恢复后自动回 true）。 */
bool yjc_input_healthy(void);

#ifdef __cplusplus
}
#endif
