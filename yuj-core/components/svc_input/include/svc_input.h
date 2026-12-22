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

#define YJC_KEY_COUNT    14
#define YJC_AXIS_COUNT   6
#define YJC_SWITCH_COUNT 4
#define YJC_CH_COUNT     12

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

typedef enum { YJC_AXIS_LX = 0, YJC_AXIS_LY, YJC_AXIS_RX, YJC_AXIS_RY, YJC_AXIS_KNOB_L, YJC_AXIS_KNOB_R } yjc_axis_id_t;

typedef struct {
    bool down;
    bool long_fired;
    uint32_t held_ms;
} yjc_key_state_t;

typedef struct {
    yjc_key_state_t keys[YJC_KEY_COUNT];
    int8_t switches[YJC_SWITCH_COUNT]; /* -1/0/+1 */
    int16_t axes[YJC_AXIS_COUNT];      /* 摇杆 ±1000：X 右正/左负、Y 上正/下负；旋钮 0（左端）..1000（右端） */
    uint32_t seq;
    uint32_t ts_ms;
} yjc_input_snapshot_t;

/** 初始化所属 HAL（ADS7828 + TCA9555/直连键），可重复调用无副作用。 */
esp_err_t yjc_input_service_init(void);

/** 创建 4ms 采样任务（优先级 20、core 0、栈 4096）。 */
esp_err_t yjc_input_service_start(void);

/** 拷贝最新快照；服务未启动返回 false。 */
bool yjc_input_snapshot(yjc_input_snapshot_t *out);

/** 同 snapshot（兼容命名）。 */
bool yjc_input_get_snapshot(yjc_input_snapshot_t *out);

/** 单轴当前值（-1000..+1000）；越界 id 返回 0。 */
int16_t yjc_input_axis(uint8_t id);

/** 单拨杆当前档位（-1/0/+1）；越界 idx 返回 0。 */
int8_t yjc_input_switch(uint8_t idx);

/** 读最近一拍各轴原始码（0–4095，按 YJC_AXIS_* 顺序，仅诊断展示）。 */
void yjc_input_get_raw_axes(uint16_t out[YJC_AXIS_COUNT]);

/** 取单键状态；越界 id 或 out 为空返回 false。 */
bool yjc_input_key(uint8_t id, yjc_key_state_t *out);

/** I2C 连续失败 ≥3 拍 → false（恢复后自动回 true）。 */
bool yjc_input_healthy(void);

/**
 * 校准（零点/行程）：上电自动 ZERO_CAPTURE 2s（期间轴输出 0）；运行中零点一阶低通慢跟踪。
 * 端点范围默认 0/4095，由 UI 校准向导写入。
 * 拨杆位映射：LEV1=P0_0/1、LEV2=P0_2/3、LEV3=P0_4/5、LEV4=P0_6/7（成对 2i/2i+1）；
 * 方向极性待实物确认，解码表后续配置化。
 */
void yjc_input_calib_start_zero(uint32_t duration_ms);
void yjc_input_calib_cancel_zero(void);
bool yjc_input_calib_zero_done(void);
void yjc_input_calib_set_axis_range(uint8_t axis, int16_t min_raw, int16_t max_raw);
void yjc_input_calib_get(uint8_t axis, int16_t *zero, int16_t *min_raw, int16_t *max_raw);

/** 6 轴校准全量快照（向导取消时回滚用）。 */
typedef struct {
    int16_t zero[YJC_AXIS_COUNT];
    int16_t min_raw[YJC_AXIS_COUNT];
    int16_t max_raw[YJC_AXIS_COUNT];
} yjc_input_calib_snapshot_t;
void yjc_input_calib_get_all(yjc_input_calib_snapshot_t *out);
void yjc_input_calib_set_all(const yjc_input_calib_snapshot_t *in);
bool yjc_input_calib_is_saved(void);

/** 行程采集：begin 后在任务内累计该轴 raw 最小/最大值，end 取回（0–5 轴，旧窗口接口）。 */
void yjc_input_calib_begin_range(uint8_t axis);
void yjc_input_calib_end_range(uint8_t axis, int16_t *min_raw, int16_t *max_raw);

/** 端点采样：start 后对指定轴 raw 采样 duration_ms 并求均值；done 后用 get 取回（不写 NVS）。 */
void yjc_input_calib_start_point(uint8_t axis, uint32_t duration_ms);
void yjc_input_calib_cancel_point(void);
bool yjc_input_calib_point_done(void);
bool yjc_input_calib_point_get(uint8_t axis, int16_t *raw_avg);

/** 校准值持久化（NVS cfg 命名空间；load 在服务 init 中自动调用）。 */
esp_err_t yjc_input_calib_save(void);
esp_err_t yjc_input_calib_load(void);

#ifdef __cplusplus
}
#endif
