#include "app.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "console.h"
#include "flashcfg.h"
#include "link.h"
#include "iwdg.h"
#include "main.h"
#include "nrf24.h"
#include "pwm.h"
#include "tim.h"
#include "timebase.h"
#include "yj_link.h"

static void pwm_dump(void)
{
    const TIM_TypeDef *t2 = htim2.Instance;
    const TIM_TypeDef *t4 = htim4.Instance;
    printf("TIM2 PSC=%lu ARR=%lu CCMR1=0x%04lX CCMR2=0x%04lX CCER=0x%04lX CCR=%lu/%lu/%lu/%lu\r\n",
           (unsigned long)t2->PSC, (unsigned long)t2->ARR, (unsigned long)t2->CCMR1,
           (unsigned long)t2->CCMR2, (unsigned long)t2->CCER, (unsigned long)t2->CCR1,
           (unsigned long)t2->CCR2, (unsigned long)t2->CCR3, (unsigned long)t2->CCR4);
    printf("TIM4 PSC=%lu ARR=%lu CCMR1=0x%04lX CCMR2=0x%04lX CCER=0x%04lX CCR=%lu/%lu/%lu/%lu\r\n",
           (unsigned long)t4->PSC, (unsigned long)t4->ARR, (unsigned long)t4->CCMR1,
           (unsigned long)t4->CCMR2, (unsigned long)t4->CCER, (unsigned long)t4->CCR1,
           (unsigned long)t4->CCR2, (unsigned long)t4->CCR3, (unsigned long)t4->CCR4);
    printf("pwm gate: %s (CCER 输出门控)\r\n",
           (t2->CCER == 0u && t4->CCER == 0u) ? "off" : "on");
}

static char s_line[64];
static unsigned s_len;
static uint32_t s_last_lq;
static uint32_t s_last_led;
static uint32_t s_last_print;

static void handle_line(char *line)
{
    if (strcmp(line, "stat") == 0) {
        printf("rx alive, ms=%lu\r\n", (unsigned long)yjr_ms_now());
        return;
    }
    if (strcmp(line, "pwmstat") == 0) {
        pwm_dump();
        return;
    }
    if (strncmp(line, "pwm gate ", 9) == 0) {
        bool on = strcmp(line + 9, "on") == 0;
        yjr_pwm_enable(on);
        printf("pwm gate %s (bench only; INIT/链路放行会覆盖)\r\n", on ? "on" : "off");
        return;
    }
    if (strcmp(line, "radio") == 0) {
        uint8_t st = 0;
        uint8_t cfg = 0;
        uint8_t rfch = 0;
        yjr_nrf24_selftest(&st, &cfg, &rfch);
        printf("nRF24 STATUS=0x%02X CONFIG=0x%02X RF_CH=0x%02X\r\n", st, cfg, rfch);
        return;
    }
    if (strncmp(line, "pwm all ", 8) == 0) {
        unsigned us = 0;
        if (sscanf(line + 8, "%u", &us) != 1) {
            printf("usage: pwm all <1000-2000>\r\n");
            return;
        }
        unsigned applied = 0;
        for (unsigned ch = 1; ch <= 8u; ch++) {
            applied = yjr_pwm_set(ch, us);
        }
        printf("pwm all %u us\r\n", applied);
        return;
    }
    if (strncmp(line, "pwm ", 4) == 0) {
        unsigned ch = 0;
        unsigned us = 0;
        unsigned applied = 0;
        if (sscanf(line + 4, "%u %u", &ch, &us) == 2) {
            applied = yjr_pwm_set(ch, us);
        }
        if (applied != 0u) {
            printf("pwm ch%u = %u us\r\n", ch, applied);
        } else {
            printf("usage: pwm <1-8> <1000-2000>\r\n");
        }
        return;
    }
    printf("unknown: %s\r\n", line);
}

static void poll_uart(void)
{
    int c;
    while ((c = yjr_console_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            if (s_len > 0u) {
                s_line[s_len] = '\0';
                handle_line(s_line);
                s_len = 0u;
            }
        } else if (s_len < sizeof(s_line) - 1u) {
            s_line[s_len++] = (char)c;
            yjr_console_putc((char)c); /* 回显 */
        }
    }
}

void app_init(void)
{
    yjr_timebase_init();
    yjr_console_init();
    yjr_pwm_init(); /* 计数器统一起动，输出门控关闭（INIT 不输出） */

    setvbuf(stdout, NULL, _IONBF, 0); /* newlib-nano 默认全缓冲 */

    bool cfg_ok = yjr_flashcfg_load(); /* 绑定/failsafe 预设，坏则回默认安全值 */
    yjr_link_init();                   /* 只清 RAM 状态；射频参数由 apply_cfg/绑定模式配置 */
    yjr_link_set_failsafe(yjr_flashcfg()->failsafe_us, yjr_flashcfg()->failsafe_ms);
    yjr_nrf24_init();

    printf("\r\nyuj-rx boot: 72MHz, build %s %s\r\n", __DATE__, __TIME__);
    printf("rx cfg: %s, failsafe=%ums\r\n", cfg_ok ? "flash" : "defaults", (unsigned)yjr_flashcfg()->failsafe_ms);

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
        printf("rx bind mode: ch=%u, 4Hz LED, waiting request\r\n", (unsigned)YJ_LINK_BIND_CH);
    } else {
        yjr_link_apply_cfg();
    }
}

void app_loop(void)
{
    HAL_IWDG_Refresh(&hiwdg);
    if (yjr_link_failsafe_take()) {
        for (unsigned ch = 1; ch <= 8u; ch++) {
            yjr_pwm_set(ch, yjr_link_failsafe_us(ch));
        }
    }
    if (yjr_ms_now() - s_last_lq >= 1000u) {
        s_last_lq = yjr_ms_now();
        yjr_link_tick_1s(s_last_lq);
    }
    /* PC13：绑定中 4Hz 快闪，failsafe 中 1Hz 周期，否则 1s 慢闪 */
    uint32_t led_half_ms = yjr_bind_active() ? 125u : yjr_link_failsafe_active() ? 250u : 1000u;
    if (yjr_ms_now() - s_last_led >= led_half_ms) {
        s_last_led = yjr_ms_now();
        HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
    }
    /* 状态行 2s 一次：打印本身阻塞轮询，缩短高频丢帧窗口 */
    if (yjr_ms_now() - s_last_print >= 2000u) {
        s_last_print = yjr_ms_now();
        yjr_link_stat_t st;
        yjr_link_stat(&st);
        printf("rx alive %lu ms, frames=%lu bad=%u hop=%u ch=%u lq_up=%u%% hb_tx=%lu hb_fail=%u cfg_fail=%u fs=%u "
               "bind=%u\r\n",
               (unsigned long)s_last_print, (unsigned long)st.rx_frames, st.rx_bad, st.last_hop, st.channel, st.lq_up,
               (unsigned long)st.hb_tx, st.hb_fail, st.cfg_fail, yjr_link_failsafe_active() ? 1u : 0u,
               yjr_bind_active() ? 1u : 0u);
    }
    if (yjr_bind_active()) {
        (void)yjr_bind_poll();
    } else {
        yjr_link_poll();
    }
    poll_uart();
}
