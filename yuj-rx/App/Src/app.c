#include "app.h"

#include <stdbool.h>
#include <stdio.h>

#define YJR_BIND_WINDOW_MS 5000u
#define YJR_UNBIND_HOLD_MS 10000u

#include "cli.h"
#include "flashcfg.h"
#include "iwdg.h"
#include "link.h"
#include "log.h"
#include "main.h"
#include "nrf24.h"
#include "pwm.h"
#include "timebase.h"
#include "yj_link.h"

static const char *TAG = "yjr";

typedef enum {
    APP_STATE_BOOT_WAIT = 0, /* 上电 5s 绑定窗口：在 app_loop 内非阻塞判定 PB11 */
    APP_STATE_RUN,           /* 正常/绑定运行态：由 link 模块状态与按键事件驱动 */
} app_state_t;

static app_state_t s_state;
static uint32_t s_boot_ms;
static uint32_t s_last_lq;
static uint32_t s_last_led;
static bool s_key_down;
static bool s_key_unbind_fired;
static uint32_t s_key_down_ms;

static void app_finish_boot(bool enter_bind)
{
    /* flash 配置在此注入链路：上电窗口结束或检测到绑定键后统一进入运行态。 */
    yjr_link_set_failsafe(yjr_flashcfg()->failsafe_us, yjr_flashcfg()->failsafe_ms);
    if (enter_bind) {
        (void)yjr_bind_enter();
        LOGI(TAG, "rx bind mode: ch=%u, 4Hz LED, waiting request", (unsigned)YJ_LINK_BIND_CH);
    } else {
        yjr_link_apply_cfg();
        LOGI(TAG, "boot window elapsed: link cfg applied (bound=%u)", (unsigned)yjr_flashcfg()->bound);
    }
    s_state = APP_STATE_RUN;
}

void app_init(void)
{
    setvbuf(stdout, NULL, _IONBF, 0); /* newlib-nano 默认全缓冲 */

    /* 串口日志环形缓冲/NVIC 就绪后再打第一条日志；CubeMX 已初始化 USART1 外设。 */
    yjr_log_init();
    LOGI(TAG, "======== yuj-rx boot ========");

    LOGI(TAG, "freq: 72MHz, build %s %s", __DATE__, __TIME__);

    yjr_timebase_init();
    yjr_pwm_init(); /* 计数器统一起动，输出门控关闭（INIT 不输出） */

    (void)yjr_flashcfg_load(); /* 绑定/failsafe 预设，坏则回默认安全值 */
    LOGI(TAG, "rx cfg: %s, failsafe=%ums", yjr_flashcfg_from_flash() ? "flash" : "defaults",
         (unsigned)yjr_flashcfg()->failsafe_ms);

    yjr_link_init();           /* 只清 RAM 状态；射频参数由 apply_cfg/绑定模式配置 */
    yjr_nrf24_init();

    /* 初始化只做外设/配置加载；上电绑定窗口与后续动作由 app_loop 状态驱动。 */
    s_state = APP_STATE_BOOT_WAIT;
    s_boot_ms = yjr_ms_now();

    LOGI(TAG, "======== yuj-rx ready ========");
    yjr_cli_prompt();
}

void app_loop(void)
{
    HAL_IWDG_Refresh(&hiwdg);
    uint32_t now = yjr_ms_now();
    if (s_state == APP_STATE_BOOT_WAIT) {
        if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
            app_finish_boot(true);
        } else if ((now - s_boot_ms) >= YJR_BIND_WINDOW_MS) {
            app_finish_boot(false);
        }
        yjr_cli_poll();
        return;
    }
    if (yjr_link_failsafe_take()) {
        for (unsigned ch = 1; ch <= 8u; ch++) {
            yjr_pwm_set(ch, yjr_link_failsafe_us(ch));
        }
    }
    /* 任意时刻长按 PB11 ≥10s：解除绑定并回未绑定/INIT */
    bool key_down = (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET);
    if (key_down) {
        if (!s_key_down) {
            s_key_down = true;
            s_key_unbind_fired = false;
            s_key_down_ms = now;
        } else if (!s_key_unbind_fired && (now - s_key_down_ms) >= YJR_UNBIND_HOLD_MS) {
            s_key_unbind_fired = true;
            yjr_link_unbind();
            LOGI(TAG, "PB11 long press: binding cleared");
        }
    } else {
        s_key_down = false;
        s_key_unbind_fired = false;
    }
    if (now - s_last_lq >= 1000u) {
        s_last_lq = now;
        yjr_link_tick_1s(s_last_lq);
    }
    /* PC13：绑定中 4Hz 快闪，failsafe 中 1Hz 周期，否则 1s 慢闪 */
    uint32_t led_half_ms = yjr_bind_active() ? 125u : yjr_link_failsafe_active() ? 250u : 1000u;
    if (now - s_last_led >= led_half_ms) {
        s_last_led = now;
        HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
    }
    if (yjr_bind_active()) {
        (void)yjr_bind_poll();
    } else {
        yjr_link_poll();
    }
    yjr_cli_poll();
}
