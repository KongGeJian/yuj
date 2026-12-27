#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "svc_led_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 状态灯服务：WS2812B（产品 Logo 背光）状态仲裁 + 灯效输出。
 * 不负责充电状态（由板载 LED2/3/4 指示）；输入为系统快照：
 * 输入故障 / 电池低电/严重低电 / 链路绑定/在线/搜索。
 */

/** 初始化 HAL 并加载 NVS 配置（cfg/led_on、cfg/led_bri）；可重复调用。 */
esp_err_t yjc_led_service_init(void);

/** 创建 50ms 灯效任务（core 0、优先级 2、栈 3072）；需先 init。 */
esp_err_t yjc_led_service_start(void);

/** 运行期开关（状态指示与 Logo 背光一起开关）。 */
void yjc_led_set_enabled(bool enabled);

/** 运行期亮度档位。 */
void yjc_led_set_brightness(yjc_led_brightness_t bri);

/** 设备检查临时覆盖：固定颜色并暂停状态灯效；测试结束必须 clear。 */
void yjc_led_set_test_rgb(uint8_t r, uint8_t g, uint8_t b);
void yjc_led_clear_test(void);

#ifdef __cplusplus
}
#endif
