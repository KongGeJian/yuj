#include "cli.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "flashcfg.h"
#include "link.h"
#include "main.h"
#include "nrf24.h"
#include "pwm.h"
#include "timebase.h"

#define CLI_LINE_MAX 64u
#define CLI_ARGS_MAX 8u
#define CLI_WATCH_MS 1000u

static char s_line[CLI_LINE_MAX];
static unsigned s_len;
static bool s_prev_cr;
static bool s_link_watch;
static uint32_t s_last_watch_ms;

static void console_puts(const char *s)
{
    while (*s != '\0') {
        yjr_log_putc(*s++);
    }
}

static void console_prompt(void)
{
    console_puts("yjr> ");
}

static bool parse_uint(const char *s, unsigned *out)
{
    unsigned v = 0;
    char tail = 0;
    if (sscanf(s, "%u%c", &v, &tail) != 1) {
        return false;
    }
    *out = v;
    return true;
}

static void pwm_dump(void)
{
    yjr_pwm_regs_t t2;
    yjr_pwm_regs_t t4;
    yjr_pwm_readback(&t2, &t4);
    printf("TIM2 PSC=%lu ARR=%lu CCMR1=0x%04lX CCMR2=0x%04lX CCER=0x%04lX CCR=%lu/%lu/%lu/%lu\r\n",
           (unsigned long)t2.psc, (unsigned long)t2.arr, (unsigned long)t2.ccmr1, (unsigned long)t2.ccmr2,
           (unsigned long)t2.ccer, (unsigned long)t2.ccr[0], (unsigned long)t2.ccr[1], (unsigned long)t2.ccr[2],
           (unsigned long)t2.ccr[3]);
    printf("TIM4 PSC=%lu ARR=%lu CCMR1=0x%04lX CCMR2=0x%04lX CCER=0x%04lX CCR=%lu/%lu/%lu/%lu\r\n",
           (unsigned long)t4.psc, (unsigned long)t4.arr, (unsigned long)t4.ccmr1, (unsigned long)t4.ccmr2,
           (unsigned long)t4.ccer, (unsigned long)t4.ccr[0], (unsigned long)t4.ccr[1], (unsigned long)t4.ccr[2],
           (unsigned long)t4.ccr[3]);
    printf("pwm gate: %s (CCER output gate)\r\n", (t2.ccer == 0u && t4.ccer == 0u) ? "off" : "on");
}

static void cmd_help(void)
{
    printf("help                     show this help\r\n");
    printf("status                   runtime summary\r\n");
    printf("reboot                   software reset\r\n");
    printf("link                     link snapshot\r\n");
    printf("link watch               continuous link snapshot (1s, Ctrl+X/C to stop)\r\n");
    printf("radio                    nRF24 register selftest\r\n");
    printf("pwm                      PWM register readback\r\n");
    printf("pwm ch <1-8> <us>        set one PWM channel (1000-2000)\r\n");
    printf("pwm ch all <us>          set all PWM channels (1000-2000)\r\n");
    printf("pwm gate on|off          PWM output gate (bench only)\r\n");
}

static void link_print(void)
{
    yjr_link_stat_t st;
    yjr_link_stat(&st);
    printf("yjr link rx=%lu rx_bad=%u up=%lu up_fail=%u hop=%u ch=%u lq_up=%u live=%u bind=%u valid=%u "
           "stored=%u fs=%u cfg_fail=%u\r\n",
           (unsigned long)st.rx_frames, st.rx_bad, (unsigned long)st.hb_tx, st.hb_fail, st.last_hop, st.channel,
           st.lq_up, yjr_link_up() ? 1u : 0u, (unsigned)st.bind, (unsigned)st.valid, (unsigned)st.stored,
           yjr_link_failsafe_active() ? 1u : 0u, st.cfg_fail);
}

static void cmd_status(void)
{
    yjr_link_stat_t st;
    yjr_link_stat(&st);
    bool fs = yjr_link_failsafe_active();
    printf("yuj-rx status build=%s %s uptime=%lu ms cfg=%s failsafe=%u live=%u bind=%u fs=%u\r\n", __DATE__, __TIME__,
           (unsigned long)yjr_ms_now(), yjr_flashcfg_from_flash() ? "flash" : "defaults",
           (unsigned)yjr_flashcfg()->failsafe_ms, yjr_link_up() ? 1u : 0u, (unsigned)st.bind, fs ? 1u : 0u);
}

static void cmd_link(int argc, char **argv)
{
    if (argc == 1) {
        link_print();
        return;
    }
    if (argc == 2 && strcmp(argv[1], "watch") == 0) {
        s_link_watch = true;
        s_last_watch_ms = yjr_ms_now();
        link_print();
        return;
    }
    printf("usage: link | link watch\r\n");
}

static void cmd_pwm(int argc, char **argv)
{
    if (argc == 1) {
        pwm_dump();
        return;
    }
    if (strcmp(argv[1], "gate") == 0) {
        if (argc != 3 || (strcmp(argv[2], "on") != 0 && strcmp(argv[2], "off") != 0)) {
            printf("usage: pwm gate on|off\r\n");
            return;
        }
        bool on = (strcmp(argv[2], "on") == 0);
        yjr_pwm_enable(on);
        printf("pwm gate %s (bench only; INIT/link enable overrides)\r\n", on ? "on" : "off");
        return;
    }
    if (strcmp(argv[1], "ch") == 0) {
        unsigned us = 0;
        if (argc == 4 && strcmp(argv[2], "all") == 0) {
            if (!parse_uint(argv[3], &us)) {
                printf("usage: pwm ch all <1000-2000>\r\n");
                return;
            }
            unsigned applied = 0;
            for (unsigned ch = 1; ch <= 8u; ch++) {
                applied = yjr_pwm_set(ch, us);
            }
            printf("pwm ch all %u us\r\n", applied);
            return;
        }
        unsigned ch = 0;
        if (argc != 4 || !parse_uint(argv[2], &ch) || !parse_uint(argv[3], &us)) {
            printf("usage: pwm ch <1-8> <1000-2000>\r\n");
            return;
        }
        unsigned applied = yjr_pwm_set(ch, us);
        if (applied != 0u) {
            printf("pwm ch%u = %u us\r\n", ch, applied);
        } else {
            printf("usage: pwm ch <1-8> <1000-2000>\r\n");
        }
        return;
    }
    printf("usage: pwm | pwm ch <1-8> <us> | pwm ch all <us> | pwm gate on|off\r\n");
}

static void cmd_radio(void)
{
    uint8_t st = 0;
    uint8_t cfg = 0;
    uint8_t rfch = 0;
    yjr_nrf24_selftest(&st, &cfg, &rfch);
    printf("nRF24 STATUS=0x%02X CONFIG=0x%02X RF_CH=0x%02X\r\n", st, cfg, rfch);
}

static int split_args(char *line, char **argv, int max_args)
{
    int argc = 0;
    char *p = line;
    while (*p != '\0' && argc < max_args) {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return argc;
}

static void cli_exec(char *line)
{
    char work[CLI_LINE_MAX];
    size_t n = strlen(line);
    if (n >= sizeof(work)) {
        n = sizeof(work) - 1u;
    }
    memcpy(work, line, n);
    work[n] = '\0';

    char *argv[CLI_ARGS_MAX] = {0};
    int argc = split_args(work, argv, CLI_ARGS_MAX);
    if (argc == 0) {
        return;
    }
    if (strcmp(argv[0], "help") == 0) {
        cmd_help();
    } else if (strcmp(argv[0], "status") == 0) {
        cmd_status();
    } else if (strcmp(argv[0], "reboot") == 0) {
        printf("rebooting...\r\n");
        yjr_log_flush();
        NVIC_SystemReset();
    } else if (strcmp(argv[0], "link") == 0) {
        cmd_link(argc, argv);
    } else if (strcmp(argv[0], "pwm") == 0) {
        cmd_pwm(argc, argv);
    } else if (strcmp(argv[0], "radio") == 0) {
        cmd_radio();
    } else {
        printf("unknown: %s\r\n", line);
    }
}

/* Ctrl+X（0x18）为主快捷键，Ctrl+C（0x03）为备选；用于取消当前输入行或停止 link watch。 */
static bool is_cancel_key(int c)
{
    return (c == 0x18 || c == 0x03);
}

static void watch_tick(void)
{
    if (!s_link_watch) {
        return;
    }
    uint32_t now = yjr_ms_now();
    if ((now - s_last_watch_ms) < CLI_WATCH_MS) {
        return;
    }
    s_last_watch_ms = now;
    link_print();
}

static void handle_byte(int c)
{
    if (c == '\r' || c == '\n') {
        /* CRLF 作为一次换行处理 */
        if (c == '\n' && s_prev_cr) {
            s_prev_cr = false;
            return;
        }
        s_prev_cr = (c == '\r');
        yjr_log_putc('\r');
        yjr_log_putc('\n');
        if (s_len > 0u) {
            s_line[s_len] = '\0';
            cli_exec(s_line);
            s_len = 0u;
            if (!s_link_watch) {
                console_puts("\r\n"); /* 命令输出后空一行再显示提示符 */
                console_prompt();
            }
        } else {
            console_prompt();
        }
    } else if (c == 0x7F || c == '\b') {
        s_prev_cr = false;
        if (s_len > 0u) {
            s_len--;
            yjr_log_putc('\b');
            yjr_log_putc(' ');
            yjr_log_putc('\b');
        }
    } else if (is_cancel_key(c)) { /* Ctrl+X/Ctrl+C：取消当前输入行 */
        s_prev_cr = false;
        s_len = 0u;
        yjr_log_putc('\r');
        yjr_log_putc('\n');
        console_prompt();
    } else if (c >= 32 && c < 127) {
        s_prev_cr = false;
        if (s_len < sizeof(s_line) - 1u) {
            s_line[s_len++] = (char)c;
            yjr_log_putc((char)c); /* 回显 */
        }
    }
}

void yjr_cli_init(void)
{
    yjr_log_init();
}

void yjr_cli_prompt(void)
{
    console_prompt();
}

void yjr_cli_poll(void)
{
    watch_tick();
    int c;
    while ((c = yjr_log_getc()) >= 0) {
        if (s_link_watch) {
            if (is_cancel_key(c)) { /* 停止 link watch 并回到提示符 */
                s_link_watch = false;
                s_prev_cr = false;
                s_len = 0u;
                console_puts("\r\n");
                console_prompt();
            }
            continue; /* 监视中忽略其他输入 */
        }
        handle_byte(c);
    }
}
