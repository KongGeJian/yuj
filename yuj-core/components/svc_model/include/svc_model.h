#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 模型服务：当前模型只读快照 + 通道映射（源/反向/微调/行程/EXPO）。
 * 唯一写者是 UI（C2 接入）；本版内置默认模型，模板/实例增删与持久化随 C2。
 * 绑定记录（模型↔接收机）随 C3 接入，本版预留接口。
 */

#define YJC_MODEL_CHANNELS 12
#define YJC_MODEL_NAME_MAX 24

typedef struct {
    char name[YJC_MODEL_NAME_MAX];
    uint8_t source[YJC_MODEL_CHANNELS]; /* 0–5 轴，6–9 拨杆（-1/0/+1），10–11 固定中位 */
    int8_t invert[YJC_MODEL_CHANNELS];
    int16_t trim[YJC_MODEL_CHANNELS];   /* ±100（≈±10%） */
    uint16_t min_us[YJC_MODEL_CHANNELS]; /* 1000..2000 */
    uint16_t max_us[YJC_MODEL_CHANNELS];
    uint16_t expo[YJC_MODEL_CHANNELS];   /* 千分比 0..1000 */
    uint16_t failsafe_us[YJC_MODEL_CHANNELS];
} yjc_model_snapshot_t;

/** 初始化默认模型（内置）。 */
esp_err_t yjc_model_init(void);

/** 当前模型只读快照（写者仅 UI/model 服务）。 */
const yjc_model_snapshot_t *yjc_model_current(void);

/**
 * 按当前输入快照与模型映射生成 12 通道脉宽（µs，1000–2000）。
 * 输入快照不可用时保持上一输出由调用方决定（本函数返回 false）。
 */
bool yjc_model_apply_channels(uint16_t us_out[YJC_MODEL_CHANNELS]);

#ifdef __cplusplus
}
#endif
