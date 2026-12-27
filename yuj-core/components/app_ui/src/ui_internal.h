#pragma once

/* app_ui 页面体系内部共享声明（仅 app_ui 组件源文件包含，不对外暴露）。 */

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "assets/icons_gen.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_io.h"
#include "lvgl.h"
#include "nvs.h"
#include "svc_diag.h"
#include "svc_feedback.h"
#include "svc_input.h"
#include "svc_led.h"
#include "svc_link.h"
#include "svc_model.h"
#include "svc_power.h"
#include "svc_storage.h"
#include "ui_components.h"
#include "ui_theme.h"
#include "yjc_events.h"
#include "yuj_build_stamp.h"
#include "yuj_version.h"

typedef enum { MODE_MAIN_A = 0, MODE_MAIN_B, MODE_DEBUG, MODE_MENU, MODE_LEVEL2 } ui_mode_t;

#define MENU_PAGES     5
#define FAULT_LOG_CAP  16
#define UI_HINT_MAIN_A "A 绑定  Menu 菜单  View 切换"
#define UI_HINT_MAIN   "Menu 菜单    View 主页切换"

/* ---- 设备检测公共类型（诊断模块对外） ---- */
typedef enum {
    DIAG_GROUP_INPUT = 0,
    DIAG_GROUP_DISPLAY,
    DIAG_GROUP_SENSOR,
    DIAG_GROUP_COMM,
    DIAG_GROUP_COUNT
} diag_group_t;

typedef enum {
    DIAG_DEV_STICKS = 0,
    DIAG_DEV_KNOBS,
    DIAG_DEV_SWITCHES,
    DIAG_DEV_KEYS,
    DIAG_DEV_DISPLAY,
    DIAG_DEV_RGB,
    DIAG_DEV_SPEAKER,
    DIAG_DEV_MOTOR,
    DIAG_DEV_MPU,
    DIAG_DEV_BATTERY,
    DIAG_DEV_CHARGE,
    DIAG_DEV_NVS,
    DIAG_DEV_TCA,
    DIAG_DEV_ADS,
    DIAG_DEV_RF,
    DIAG_DEV_COUNT
} diag_dev_t;

typedef enum { DIAG_ST_UNKNOWN = 0, DIAG_ST_NORMAL, DIAG_ST_ABNORMAL } diag_status_t;

typedef enum {
    DIAG_STATE_LIST = 0,
    DIAG_STATE_DETAIL,
    DIAG_STATE_CHECK,
    DIAG_STATE_KEYS,
    DIAG_STATE_DISPLAY,
    DIAG_STATE_AXIS_CAL,
    DIAG_STATE_BAT_CAL,
    DIAG_STATE_MPU_CAL,
} diag_state_t;

typedef struct {
    uint8_t group;
    const char *label;
    bool calibratable;
} diag_dev_meta_t;

/* ---- 页面接口：由 ui_pages.c 路由统一调度 ---- */
typedef struct {
    void (*enter)(void);                             /* 重置状态并构建页面（可空：占位页由路由直接构建） */
    bool (*on_key)(uint8_t key_id);                  /* 非全局键处理；返回 true 表示已处理并刷新提示 */
    void (*on_tick)(void);                           /* 10Hz 刷新（可空） */
    const char *(*hint)(void);                       /* 本页底部提示（可空） */
    void (*leave)(void);                             /* 离开页面清理（可空） */
    bool (*modal_key)(uint8_t key_id, int event_id); /* 模态按键拦截（可空）；返回 true 表示消费 */
} ui_page_ops_t;

/* ---- ui_pages.c（路由/公共状态/故障日志/配置） ---- */
extern ui_mode_t s_main_mode;
extern bool s_newbie;
extern bool s_muted;
extern bool s_beep;
extern bool s_backlight;
extern bool s_debug_page;
extern bool s_led_on;
extern uint8_t s_led_bri;
extern uint16_t s_bl_timeout_s;
extern int64_t s_last_activity_us;
extern bool s_bl_sleeping;
extern bool s_bl_lit;
extern lv_obj_t *s_page_area;
extern lv_obj_t *s_level2;

void log_clear(void);
void log_add(const char *what);
uint8_t fault_log_count(void);
const char *fault_log_at(uint8_t idx);
void cfg_set_u8(const char *key, uint8_t v);
uint8_t cfg_get_u8(const char *key, uint8_t def);
uint8_t ui_nav_step(void);

/* ---- pages/page_main.c（A/B 主界面） ---- */
void page_main_build(lv_obj_t *parent);
void page_main_refresh(ui_mode_t mode, const yjc_input_snapshot_t *in, const yjc_power_snapshot_t *pw,
                       const yjc_link_status_t *lk);
void page_main_set_mode(ui_mode_t mode);

/* ---- pages/page_debug.c（DEBUG 主页） ---- */
void debug_page_build(lv_obj_t *parent);
void debug_page_refresh(void);
void debug_page_set_visible(bool visible);
void debug_page_scroll(int32_t dy);
void debug_page_log_init(void);

/* ---- pages/page_model.c（模型管理） ---- */
extern const ui_page_ops_t model_page_ops;

/* ---- pages/page_settings.c（系统设置） ---- */
extern const ui_page_ops_t settings_page_ops;
void settings_page_build(void);
void settings_page_exit_diag(void);

/* ---- pages/page_stub.c（阶段二/三占位页） ---- */
extern const ui_page_ops_t stub_page_ops;
void page_stub_build(lv_obj_t *parent, uint8_t page);

/* ---- pages/page_diag.c（设备检测，供 settings / calib 调用） ---- */
extern const diag_dev_meta_t k_diag_devs[DIAG_DEV_COUNT];
extern const char *const k_diag_axis_names[YJC_AXIS_COUNT];

void diag_page_build(void);
bool diag_page_key(uint8_t key_id);
void diag_page_tick(void);
void diag_page_enter(void);
void diag_page_leave(void);
bool diag_modal_key(uint8_t key_id, int event_id);
const char *diag_hint(void);
void diag_probe_all(void);
void diag_rebuild(void);
uint8_t diag_current_item(void);
void diag_back_to_detail(uint8_t detail_sel, bool probe);
lv_obj_t *diag_value_label(lv_obj_t *parent, int y, const char *label);
void fmt_scale(char *buf, size_t n, int32_t q16);

void diag_test_rows_clear(void);
void diag_motor_test_build(void);
void diag_speaker_test_build(void);
bool diag_test_key(uint8_t key_id, bool motor);
void diag_keys_build(void);
void diag_keys_tick(void);
void diag_display_build(void);
void diag_test_refresh(bool motor);
void diag_test_reset(uint8_t dev);
void diag_display_next(void);

/* ---- pages/page_calib.c（校准向导，供 diag 调用） ---- */
void diag_axis_cal_build(void);
void diag_bat_cal_build(void);
void diag_mpu_cal_build(void);
uint8_t calib_enter(uint8_t dev);
bool calib_key(uint8_t key_id, uint8_t state);
void calib_tick(uint32_t ms);
void calib_cancel(void);
const char *calib_hint(uint8_t state, uint8_t dev);
