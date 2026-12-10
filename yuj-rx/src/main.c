#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "clk.h"
#include "flashcfg.h"
#include "iwdg.h"
#include "link.h"
#include "nrf24.h"
#include "pwm.h"
#include "rx_hw.h"
#include "uart.h"
#include "yj_link.h"

void SysTick_Handler(void)
{
    yjr_g_ms++;
    yjr_link_tick_1ms(); /* 只置 failsafe 标志，不碰 SPI/串口 */
}

static void led_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_IOPCEN;
    rx_gpio_cfg(GPIOC, 13u, 0x0u, 0x2u); /* 通用推挽 2MHz，低有效 */
    GPIOC->BSRR = (1u << 13);           /* 熄 */
}

static char s_line[64];
static unsigned s_len;

static void handle_line(char *line)
{
    if (strcmp(line, "stat") == 0) {
        printf("rx alive, ms=%lu\r\n", (unsigned long)yjr_g_ms);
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
    while ((c = yjr_uart_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            if (s_len > 0u) {
                s_line[s_len] = '\0';
                handle_line(s_line);
                s_len = 0u;
            }
        } else if (s_len < sizeof(s_line) - 1u) {
            s_line[s_len++] = (char)c;
            yjr_uart_putc((char)c); /* 回显 */
        }
    }
}

int main(void)
{
    yjr_clk_init_72mhz();
    led_init();
    yjr_uart_init();
    /* PB11 绑定键：上拉输入、按下接地（须在 5s 采样前配置；先开 GPIOB 时钟） */
    RCC_APB2ENR |= RCC_APB2ENR_IOPBEN;
    rx_gpio_cfg(GPIOB, 11u, 0x2u, 0x0u);
    GPIOB->ODR |= (1u << 11);
    yjr_pwm_init(); /* 末尾 CCER=0：上电未收到有效控制帧前不输出 */
    bool cfg_ok = yjr_flashcfg_load(); /* 绑定/failsafe 预设，坏则回默认安全值 */
    yjr_nrf24_init();
    yjr_link_init(); /* 只清 RAM 状态；射频参数由 apply_cfg/绑定模式配置 */
    yjr_link_set_failsafe(yjr_flashcfg()->failsafe_us, yjr_flashcfg()->failsafe_ms);
    setvbuf(stdout, NULL, _IONBF, 0); /* nano+nosys 默认全缓冲 */
    yjr_systick_init_1ms();

    printf("\r\nyuj-rx boot: 72MHz, build %s %s\r\n", __DATE__, __TIME__);
    printf("rx cfg: %s, failsafe=%ums\r\n", cfg_ok ? "flash" : "defaults",
           (unsigned)yjr_flashcfg()->failsafe_ms);
    yjr_iwdg_init_ms(1000u);

    /* 上电 5s 内按住 PB11 进绑定；否则按 flash 地址/种子起链路 */
    bool bind = false;
    uint32_t t0 = yjr_g_ms;
    while ((yjr_g_ms - t0) < 5000u) {
        if ((GPIOB->IDR & (1u << 11)) == 0u) {
            bind = true;
            break;
        }
        yjr_iwdg_feed();
    }
    if (bind) {
        (void)yjr_bind_enter();
        printf("rx bind mode: ch=%u, 4Hz LED, waiting request\r\n", (unsigned)YJ_LINK_BIND_CH);
    } else {
        yjr_link_apply_cfg();
    }

    uint32_t last_lq = 0;
    uint32_t last_led = 0;
    uint32_t last_print = 0;
    for (;;) {
        yjr_iwdg_feed();
        if (yjr_link_failsafe_take()) {
            for (unsigned ch = 1; ch <= 8u; ch++) {
                yjr_pwm_set(ch, yjr_link_failsafe_us(ch));
            }
        }
        if (yjr_g_ms - last_lq >= 1000u) {
            last_lq = yjr_g_ms;
            yjr_link_tick_1s(yjr_g_ms);
        }
        /* PC13：绑定中 4Hz 快闪（125ms 翻转），failsafe 中 1Hz 周期（250ms 翻转），否则 1s 慢闪 */
        uint32_t led_half_ms = yjr_bind_active() ? 125u
                               : yjr_link_failsafe_active() ? 250u
                                                              : 1000u;
        if (yjr_g_ms - last_led >= led_half_ms) {
            last_led = yjr_g_ms;
            GPIOC->ODR ^= (1u << 13);
        }
        /* 状态行 2s 一次：打印本身阻塞轮询，缩短高频丢帧窗口 */
        if (yjr_g_ms - last_print >= 2000u) {
            last_print = yjr_g_ms;
            yjr_link_stat_t st;
            yjr_link_stat(&st);
            printf("rx alive %lu ms, frames=%lu bad=%u hop=%u ch=%u lq_up=%u%% hb_tx=%lu hb_fail=%u cfg_fail=%u fs=%u bind=%u\r\n",
                   (unsigned long)yjr_g_ms, (unsigned long)st.rx_frames, st.rx_bad, st.last_hop, st.channel,
                   st.lq_up, (unsigned long)st.hb_tx, st.hb_fail, st.cfg_fail,
                   yjr_link_failsafe_active() ? 1u : 0u, yjr_bind_active() ? 1u : 0u);
        }
        if (yjr_bind_active()) {
            (void)yjr_bind_poll();
        } else {
            yjr_link_poll();
        }
        poll_uart();
    }
}
