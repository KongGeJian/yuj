#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "esp_event.h"

/* 事件基（定义放各自服务源文件：svc_input.c / svc_power.c / svc_link.c / svc_model.c） */
ESP_EVENT_DECLARE_BASE(YJC_EVENT_INPUT);
ESP_EVENT_DECLARE_BASE(YJC_EVENT_POWER);
ESP_EVENT_DECLARE_BASE(YJC_EVENT_LINK);
ESP_EVENT_DECLARE_BASE(YJC_EVENT_MODEL);

typedef enum { YJC_KEY_DOWN = 1, YJC_KEY_LONG, YJC_KEY_UP } yjc_key_event_id_t;
typedef struct {
    uint8_t key_id;
    uint32_t held_ms;
} yjc_key_event_t;

typedef enum { YJC_CHARGE_CHANGED = 1, YJC_BATT_LEVEL, YJC_BATT_LOW, YJC_BATT_CRITICAL } yjc_power_event_id_t;
typedef struct {
    uint8_t charge_state;
    uint8_t level;
    uint16_t mv;
} yjc_power_event_t;

typedef enum { YJC_LINK_UP = 1, YJC_LINK_DOWN, YJC_BIND_OK, YJC_BIND_TIMEOUT } yjc_link_event_id_t;

typedef enum { YJC_MODEL_CHANGED = 1 } yjc_model_event_id_t;

/* 反馈动作 ID（表驱动） */
typedef enum {
    YJC_FB_MENU_MOVE = 1,
    YJC_FB_CONFIRM,
    YJC_FB_BACK,
    YJC_FB_KEY,
    YJC_FB_LOW_BATTERY,
    YJC_FB_CRITICAL,
    YJC_FB_LINK_DOWN,
    YJC_FB_MODEL_SWITCH,
    YJC_FB_BIND_OK,
    YJC_FB_CHARGE_FAULT
} yjc_feedback_id_t;
