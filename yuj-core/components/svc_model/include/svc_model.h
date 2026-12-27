#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "yj_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 模型服务：模板 → 实例两级；当前模型只读快照；实例（含绑定信息）持久化到 NVS。
 * 模型配置由 UI 写；绑定信息由 svc_link 绑定成功或 UI 解除绑定时写。
 */

#define YJC_MODEL_CHANNELS 12
#define YJC_MODEL_NAME_MAX 24
#define YJC_MODEL_MAX      8

/** 模型 ↔ 接收机绑定信息（随模型实例持久化）。 */
typedef struct {
    bool bound;
    uint8_t addr[YJ_LINK_ADDR_LEN];
    uint32_t seed;
} yjc_model_binding_t;

/* 模板 ID 顺序与 docs/icons/1.模型管理 下 PNG 文件序号一一对应（图标直接按 id 取，不维护映射表）。
 * 扩展模板：追加到末尾并同步新增图标，保持 id == 图标序号。 */
typedef enum {
    YJC_TPL_FIXEDWING = 0, /* 1 固定翼无人机 */
    YJC_TPL_MULTIROTOR,    /* 2 多旋翼无人机 */
    YJC_TPL_WHEELED,       /* 3 轮式车 */
    YJC_TPL_TRACKED,       /* 4 履带差速车 */
    YJC_TPL_BOAT,          /* 5 船艇（映射同轮式车，参数独立） */
    YJC_TPL_SUBMARINE,     /* 6 潜艇 */
    YJC_TPL_ENGINEERING,   /* 7 工程车 */
    YJC_TPL_COUNT
} yjc_template_id_t;

typedef struct {
    uint8_t tpl; /* yjc_template_id_t */
    char name[YJC_MODEL_NAME_MAX];
    /* 通道参数（模板默认，实例可后续编辑） */
    uint8_t source[YJC_MODEL_CHANNELS]; /* 0–5 轴，6–9 拨杆，10–11 固定中位 */
    int8_t invert[YJC_MODEL_CHANNELS];
    int16_t trim[YJC_MODEL_CHANNELS];
    uint16_t min_us[YJC_MODEL_CHANNELS];
    uint16_t max_us[YJC_MODEL_CHANNELS];
    uint16_t expo[YJC_MODEL_CHANNELS];
    uint16_t failsafe_us[YJC_MODEL_CHANNELS];
    /* 绑定信息：随模型保存，删除模型一并删除 */
    uint8_t bound;
    uint8_t bind_addr[YJ_LINK_ADDR_LEN];
    uint32_t bind_seed;
} yjc_model_t;

/** 初始化：从 NVS 载入实例表；无记录时按默认模板创建 1 个实例。 */
esp_err_t yjc_model_init(void);

uint8_t yjc_model_count(void);
const yjc_model_t *yjc_model_at(uint8_t idx);

/** UI 编辑用可变指针（仅 UI 写；改后调 yjc_model_save）。 */
yjc_model_t *yjc_model_edit(uint8_t idx);
uint8_t yjc_model_current_index(void);
const yjc_model_t *yjc_model_current(void);

/** 选择当前模型（越界返回错误）。 */
esp_err_t yjc_model_select(uint8_t idx);

/** 按模板创建实例；name 为 NULL 时自动命名（模板名 + 两位序号，按模板取表内未用最小编号）。 */
esp_err_t yjc_model_create(uint8_t tpl, const char *name, uint8_t *out_idx);

/** 删除实例（至少保留 1 个；当前模型被删则自动切到 0）。 */
esp_err_t yjc_model_delete(uint8_t idx);

const char *yjc_model_template_name(uint8_t tpl);

/** 模板使用的通道数（1..YJC_MODEL_CHANNELS）；B 页按此数量展示通道条。 */
uint8_t yjc_model_template_channel_count(uint8_t tpl);

/** 当前模型 + 输入快照 → 12 通道脉宽（1000–2000µs）。输入不可用返回 false。 */
bool yjc_model_apply_channels(uint16_t us_out[YJC_MODEL_CHANNELS]);

/** 持久化实例表（UI 在 500ms 防抖后调用）。 */
esp_err_t yjc_model_save(void);

/** 取指定模型的绑定信息；返回是否已绑定（out 可为 NULL）。 */
bool yjc_model_binding_get(uint8_t idx, yjc_model_binding_t *out);

/** 写入指定模型的绑定信息并落盘；绑定成功由 svc_link 调用。 */
esp_err_t yjc_model_binding_set(uint8_t idx, const uint8_t addr[YJ_LINK_ADDR_LEN], uint32_t seed);

/** 清除指定模型的绑定信息并落盘。 */
esp_err_t yjc_model_binding_clear(uint8_t idx);

#ifdef __cplusplus
}
#endif
