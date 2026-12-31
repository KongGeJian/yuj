#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    YJC_LED_STATE_FAULT = 0, /* 系统故障：红 + 4Hz 快闪 */
    YJC_LED_STATE_CRITICAL,  /* 严重低电：红 + 1s 快呼吸 */
    YJC_LED_STATE_LOW,       /* 低电：橙黄 + 2s 慢呼吸 */
    YJC_LED_STATE_BINDING,   /* 绑定中：蓝 + 4Hz 快闪 */
    YJC_LED_STATE_LINK_UP,   /* 链路在线：绿 + 1s 快呼吸 */
    YJC_LED_STATE_SEARCH,    /* 搜索/未连接：蓝 + 2s 慢呼吸 */
} yjc_led_state_t;

typedef enum { YJC_LED_BRI_LOW = 0, YJC_LED_BRI_MID, YJC_LED_BRI_HIGH, YJC_LED_BRI_COUNT } yjc_led_brightness_t;

#ifdef __cplusplus
}
#endif
