#pragma once

#include <stdint.h>

/** 页面体系：A/B 主界面、一级 5 页轮播、二级示例页。须在 LVGL 锁内调用。 */
void ui_pages_init(void);

/** 10Hz 快照绑定（LVGL 锁内）。 */
void ui_pages_tick(void);

/** 按键事件（LVGL 锁内）：key_id 见 svc_input.h，event 见 yjc_events.h。 */
void ui_pages_key(uint8_t key_id, int event_id);
