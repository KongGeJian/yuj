#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UI 应用层（LVGL）。所有 lv_* 调用只在 UI 任务或持 lv_lock 时进行（yuj-core/law §2）。
 */
/**
 * 初始化 LVGL 端口与首屏 splash（显示 HAL 未初始化时一并初始化），并点亮背光。
 * 调用上下文：app_main，尽早调用（输入 HAL 初始化之后）；仅调用一次。
 */
esp_err_t yjc_ui_init(void);

/**
 * 服务就绪后构建页面体系并启动 10Hz 刷新/按键事件分发。
 * splash 最短展示 max(UI_SPLASH_MIN_MS, 页面就绪耗时) 后自动移除。
 * 调用上下文：app_main，各服务初始化/启动完成后；仅调用一次。
 */
esp_err_t yjc_ui_pages_start(void);

/** 当前固件构建编号（构建期生成，格式 YYYYMMDD.HHMMSS，与关于页展示一致）。 */
const char *yjc_ui_build_stamp(void);

/** splash 是否已移除；UI 未初始化时为 true（供 CLI 延迟提示符，避免打断启动日志）。 */
bool yjc_ui_splash_done(void);

#ifdef __cplusplus
}
#endif
