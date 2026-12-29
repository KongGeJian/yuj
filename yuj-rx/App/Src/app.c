#include "app.h"

#include <stdbool.h>
#include <stdio.h>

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

static uint32_t s_last_lq;
static uint32_t s_last_led;
static bool s_key_down;
static bool s_key_unbind_fired;
static uint32_t s_key_down_ms;

void app_init(void)
{
    setvbuf(stdout, NULL, _IONBF, 0); /* newlib-nano 默认全缓冲 */

    yjr_timebase_init();
    yjr_cli_init();
    yjr_pwm_init(); /* 计数器统一起动，输出门控关闭（INIT 不输出） */

    LOGI(TAG, "======== yuj-rx boot ========");

    (void)yjr_flashcfg_load(); /* 绑定/failsafe 预设，坏则回默认安全值 */
    yjr_link_init();           /* 只清 RAM 状态；射频参数由 apply_cfg/绑定模式配置 */
    yjr_link_set_failsafe(yjr_flashcfg()->failsafe_us, yjr_flashcfg()->failsafe_ms);
    yjr_nrf24_init();

    LOGI(TAG, "freq: 72MHz, build %s %s", __DATE__, __TIME__);
    LOGI(TAG, "rx cfg: %s, failsafe=%ums", yjr_flashcfg_from_flash() ? "flash" : "defaults",
         (unsigned)yjr_flashcfg()->failsafe_ms);

    /* 上电 5s 内按住 PB11 进绑定；否则按 flash 地址/种子起链路 */
    bool bind = false;
    uint32_t t0 = yjr_ms_now();
    while ((yjr_ms_now() - t0) < 5000u) {
        if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
            bind = true;
            break;
        }
        HAL_IWDG_Refresh(&hiwdg);
    }
    if (bind) {
        (void)yjr_bind_enter();
        LOGI(TAG, "rx bind mode: ch=%u, 4Hz LED, waiting request", (unsigned)YJ_LINK_BIND_CH);
    } else {
        yjr_link_apply_cfg();
    }

    LOGI(TAG, "======== yuj-rx ready ========");
    yjr_cli_prompt();
}

void app_loop(void)
{
    HAL_IWDG_Refresh(&hiwdg);
    if (yjr_link_failsafe_take()) {
        for (unsigned ch = 1; ch <= 8u; ch++) {
            yjr_pwm_set(ch, yjr_link_failsafe_us(ch));
        }
    }
    uint32_t now = yjr_ms_now();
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
