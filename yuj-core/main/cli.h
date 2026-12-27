#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 启动最小串口调试 CLI（USB Serial/JTAG 控制台）；幂等调用只会启动一次。 */
void yjc_cli_start(void);

/** 标记 UI/LVGL 是否已接管显示屏；已接管时 disp 命令拒绝直接刷屏。 */
void yjc_cli_set_ui_ready(bool ready);

#ifdef __cplusplus
}
#endif
