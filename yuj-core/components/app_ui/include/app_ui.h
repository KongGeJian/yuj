#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UI 应用层（LVGL）。所有 lv_* 调用只在 UI 任务或持 lv_lock 时进行（yuj-core/law §2）。
 */
/**
 * 初始化 LVGL 端口与首屏 splash（显示 HAL 未初始化时一并初始化），并点亮背光。
 * 调用上下文：app_main，服务启动后；仅调用一次。
 */
esp_err_t yjc_ui_init(void);

#ifdef __cplusplus
}
#endif
