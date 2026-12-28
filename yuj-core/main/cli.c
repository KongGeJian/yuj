#include "cli.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "board.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_display.h"
#include "hal_io.h"
#include "svc_diag.h"
#include "app_ui.h"
#include "svc_input.h"
#include "svc_link.h"

static volatile bool s_ui_ready;
static bool s_started;
static bool s_link_watch;
static int64_t s_link_watch_next_us;

void yjc_cli_set_ui_ready(bool ready)
{
    s_ui_ready = ready;
}

static void cli_help(void)
{
    printf("help                          show this help\r\n");
    printf("status                        boot/firmware/service summary\r\n");
    printf("link                          link snapshot\r\n");
    printf("link watch                    continuous link snapshot (1s, Ctrl+X/C to stop)\r\n");
    printf("i2c                           probe I2C addresses (0x20/0x21/0x48/0x68)\r\n");
    printf("disp fill <rrggbb>            fill LCD (UI not running only)\r\n");
    printf("disp bars                     color bars (UI not running only)\r\n");
    printf("disp bl on|off                backlight on/off\r\n");
    printf("input                         input service snapshot\r\n");
    printf("reboot                        software reset\r\n");
}

static void cli_status(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    yjc_link_status_t lk = {0};
    bool lk_ok = (yjc_link_status(&lk) == ESP_OK);
    uint32_t up_s = (uint32_t)(esp_timer_get_time() / 1000000);

    printf("version: %s\r\n", desc != NULL ? desc->version : "unknown");
    printf("build:   %s\r\n", yjc_ui_build_stamp());
    printf("idf:     %s\r\n", esp_get_idf_version());
    printf("chip:    ESP32-S3 %uc rev%d\r\n", (unsigned)chip.cores, (int)chip.revision);
    printf("uptime:  %lus\r\n", (unsigned long)up_s);
    printf("input:   %s\r\n", yjc_input_healthy() ? "ok" : "FAULT");
    printf("ui:      %s\r\n", s_ui_ready ? "running" : "down");
    if (lk_ok) {
        printf("link:    tx=%lu tx_fail=%lu up=%lu hop=%u ch=%u live=%u bind=%u\r\n", (unsigned long)lk.tx,
               (unsigned long)lk.tx_fail, (unsigned long)lk.rx, (unsigned)lk.hop, (unsigned)lk.channel, lk.up ? 1u : 0u,
               (unsigned)lk.bind);
    }
}

static bool cli_link_print(void)
{
    yjc_link_status_t lk = {0};
    if (yjc_link_status(&lk) != ESP_OK) {
        printf("link status unavailable\r\n");
        return false;
    }
    printf("yjc link tx=%lu tx_fail=%lu up=%lu up_fail=%lu hop=%u ch=%u lq_up=%u lq_down=%u live=%u bind=%u "
           "round=%u valid=%u stored=%u batt=%u.%02uV echo_mismatch=%lu\r\n",
           (unsigned long)lk.tx, (unsigned long)lk.tx_fail, (unsigned long)lk.rx, (unsigned long)lk.up_fail,
           (unsigned)lk.hop, (unsigned)lk.channel, (unsigned)lk.lq_up, (unsigned)lk.lq_down, lk.up ? 1u : 0u,
           (unsigned)lk.bind, (unsigned)lk.bind_round, lk.bind_valid ? 1u : 0u, lk.bind_stored ? 1u : 0u,
           (unsigned)(lk.batt_cv / 100u), (unsigned)(lk.batt_cv % 100u), (unsigned long)lk.echo_mismatch);
    return true;
}

static void cli_link(int argc, char **argv)
{
    if (argc == 1) {
        cli_link_print();
        return;
    }
    if (argc == 2 && strcmp(argv[1], "watch") == 0) {
        s_link_watch = true;
        s_link_watch_next_us = esp_timer_get_time() + 1000000;
        cli_link_print();
        return;
    }
    printf("usage: link | link watch\r\n");
}

static void cli_i2c(void)
{
    yjc_diag_i2c_t d = {0};
    esp_err_t err = yjc_diag_i2c_probe(&d);
    printf("i2c0: %s 0x48 ADS7828=%s 0x68 MPU6050=%s\r\n", d.i2c0_ok ? "ok" : "DOWN", d.ads7828_ack ? "ACK" : "NO",
           d.mpu6050_ack ? "ACK" : "NO");
    printf("i2c1: %s 0x20 TCA1=%s 0x21 TCA2=%s\r\n", d.i2c1_ok ? "ok" : "DOWN", d.tca1_ack ? "ACK" : "NO",
           d.tca2_ack ? "ACK" : "NO");
    if (err != ESP_OK) {
        printf("note: %s\r\n", esp_err_to_name(err));
    }
}

static bool parse_hex_rgb(const char *s, uint32_t *out)
{
    if (s == NULL) {
        return false;
    }
    if (*s == '#') {
        s++;
    }
    size_t len = strlen(s);
    if (len != 6) {
        return false;
    }
    uint32_t v = 0;
    for (size_t i = 0; i < len; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return false;
        }
        v = (v << 4) |
            (uint32_t)(isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower((unsigned char)s[i]) - 'a' + 10));
    }
    *out = v;
    return true;
}

static void cli_disp(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: disp fill <rrggbb> | disp bars | disp bl on|off\r\n");
        return;
    }
    if (strcmp(argv[1], "bl") == 0) {
        if (argc < 3 || (strcmp(argv[2], "on") != 0 && strcmp(argv[2], "off") != 0)) {
            printf("usage: disp bl on|off\r\n");
            return;
        }
        esp_err_t err = io_backlight_set(strcmp(argv[2], "on") == 0);
        printf("backlight %s: %s\r\n", argv[2], esp_err_to_name(err));
        return;
    }
    if (s_ui_ready) {
        printf("disp refused: UI is running (use Device Check page)\r\n");
        return;
    }
    if (display_panel() == NULL) {
        esp_err_t err = yjc_display_init();
        if (err != ESP_OK) {
            printf("disp init failed: %s\r\n", esp_err_to_name(err));
            return;
        }
    }
    if (strcmp(argv[1], "fill") == 0) {
        uint32_t rgb = 0;
        if (argc < 3 || !parse_hex_rgb(argv[2], &rgb)) {
            printf("usage: disp fill <rrggbb>\r\n");
            return;
        }
        uint16_t c = (uint16_t)((((rgb >> 16) & 0xF8u) << 8) | (((rgb >> 8) & 0xFCu) << 3) | ((rgb & 0xF8u) >> 3));
        esp_err_t err = display_fill(c);
        printf("disp fill 0x%06lX -> 0x%04X: %s\r\n", (unsigned long)rgb, (unsigned)c, esp_err_to_name(err));
    } else if (strcmp(argv[1], "bars") == 0) {
        esp_err_t err = display_color_bars();
        printf("disp bars: %s\r\n", esp_err_to_name(err));
    } else {
        printf("usage: disp fill <rrggbb> | disp bars | disp bl on|off\r\n");
    }
}

static void cli_input(void)
{
    yjc_input_snapshot_t in;
    if (!yjc_input_snapshot(&in)) {
        printf("input snapshot unavailable\r\n");
        return;
    }
    uint16_t keys = 0;
    for (uint8_t i = 0; i < YJC_KEY_COUNT; i++) {
        if (in.keys[i].down) {
            keys |= (uint16_t)(1u << i);
        }
    }
    printf("seq=%lu ts=%lums axes LX=%d LY=%d RX=%d RY=%d KL=%d KR=%d\r\n", (unsigned long)in.seq,
           (unsigned long)in.ts_ms, in.axes[YJC_AXIS_LX], in.axes[YJC_AXIS_LY], in.axes[YJC_AXIS_RX],
           in.axes[YJC_AXIS_RY], in.axes[YJC_AXIS_KNOB_L], in.axes[YJC_AXIS_KNOB_R]);
    printf("sw=%d/%d/%d/%d keys=0x%04X\r\n", in.switches[0], in.switches[1], in.switches[2], in.switches[3], keys);
}

static void cli_exec(char *line)
{
    char *save = NULL;
    char *argv[6] = {0};
    int argc = 0;
    for (char *tok = strtok_r(line, " \t", &save); tok != NULL && argc < 6; tok = strtok_r(NULL, " \t", &save)) {
        argv[argc++] = tok;
    }
    if (argc == 0) {
        return;
    }
    if (strcmp(argv[0], "help") == 0) {
        cli_help();
    } else if (strcmp(argv[0], "status") == 0) {
        cli_status();
    } else if (strcmp(argv[0], "link") == 0) {
        cli_link(argc, argv);
    } else if (strcmp(argv[0], "i2c") == 0) {
        cli_i2c();
    } else if (strcmp(argv[0], "disp") == 0) {
        cli_disp(argc, argv);
    } else if (strcmp(argv[0], "input") == 0) {
        cli_input();
    } else if (strcmp(argv[0], "reboot") == 0) {
        printf("rebooting...\r\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(50));
        esp_restart();
    } else {
        printf("unknown command '%s' (type 'help')\r\n", argv[0]);
    }
}

/* 提示符/逐字回显无换行，直接写 stdout fd，避免 stdio 行缓冲滞留到下一次回车 */
static void cli_write_raw(const char *s)
{
    ssize_t n = write(STDOUT_FILENO, s, strlen(s));
    (void)n;
    /* USB-Serial-JTAG 默认 VFS 仅在遇到 '\n' 时 flush TX FIFO；
     * 无换行提示符/回显需显式 fsync 才会立即送到主机。 */
    (void)fsync(STDOUT_FILENO);
}

/* Ctrl+X（0x18）为主快捷键，Ctrl+C（0x03）为备选；用于取消当前输入行或停止 link watch。 */
static bool is_cancel_key(int c)
{
    return (c == 0x18 || c == 0x03);
}

static void cli_watch_tick(void)
{
    if (!s_link_watch) {
        return;
    }
    int64_t now = esp_timer_get_time();
    if (now < s_link_watch_next_us) {
        return;
    }
    s_link_watch_next_us = now + 1000000;
    cli_link_print();
}

static void cli_task(void *arg)
{
    (void)arg;
    char line[128];
    size_t len = 0;
    bool prev_cr = false;
    /* 等 splash 移除日志输出后再打印提示符，避免提示符被 LVGL 任务的日志顶到上一行 */
    for (int i = 0; i < 60 && !yjc_ui_splash_done(); i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    cli_write_raw("\r\nyjc> ");
    for (;;) {
        cli_watch_tick();
        char c = 0;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n <= 0) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (s_link_watch) {
            if (is_cancel_key((int)(unsigned char)c)) { /* 停止 link watch 并回到提示符 */
                s_link_watch = false;
                prev_cr = false;
                len = 0;
                cli_write_raw("\r\nyjc> ");
            }
            continue; /* 监视中忽略其他输入 */
        }
        if (c == '\r' || c == '\n') {
            /* CRLF 作为一次换行处理 */
            if (c == '\n' && prev_cr) {
                prev_cr = false;
                continue;
            }
            prev_cr = (c == '\r');
            cli_write_raw("\r\n");
            line[len] = '\0';
            if (len > 0) {
                cli_exec(line);
                if (!s_link_watch) {
                    cli_write_raw("\r\n"); /* 命令输出后空一行再显示提示符 */
                }
            }
            len = 0;
            if (!s_link_watch) {
                cli_write_raw("yjc> ");
            }
        } else {
            prev_cr = false;
            if (is_cancel_key(c)) { /* Ctrl+X/Ctrl+C：取消当前输入行 */
                len = 0;
                cli_write_raw("\r\nyjc> ");
            } else if (c == 0x7F || c == '\b') {
                if (len > 0) {
                    len--;
                    cli_write_raw("\b \b");
                }
            } else if (c >= 32 && c < 127 && len < sizeof(line) - 1) {
                line[len++] = c;
                char echo[2] = {c, '\0'};
                cli_write_raw(echo);
            }
        }
    }
}

void yjc_cli_start(void)
{
    if (s_started) {
        return;
    }
    s_started = true;
    if (xTaskCreatePinnedToCore(cli_task, "cli", 3072, NULL, 1, NULL, 0) != pdPASS) {
        s_started = false;
        printf("cli task create failed\r\n");
    }
}
