#include <stdarg.h>
#include <stdint.h>

#include "stdio.h"

#include "uart.h"

static int emit(char c)
{
    yjr_uart_putc(c);
    return 1;
}

static int put_str(const char *s)
{
    int n = 0;
    while (*s != '\0') {
        n += emit(*s++);
    }
    return n;
}

static int put_uint(uint32_t v, uint32_t base, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[32];
    unsigned i = 0u;
    do {
        buf[i++] = digits[v % base];
        v /= base;
    } while (v != 0u);
    int n = 0;
    while (i > 0u) {
        n += emit(buf[--i]);
    }
    return n;
}

int printf(const char *fmt, ...)
{
    int n = 0;
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p != '\0'; p++) {
        if (*p != '%') {
            n += emit(*p);
            continue;
        }
        p++;
        int is_long = 0;
        if (*p == 'l') {
            is_long = 1;
            p++;
        }
        switch (*p) {
        case '%':
            n += emit('%');
            break;
        case 'c':
            n += emit((char)va_arg(ap, int));
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            n += put_str(s != NULL ? s : "(null)");
            break;
        }
        case 'd':
        case 'i': {
            long v = is_long ? va_arg(ap, long) : (long)va_arg(ap, int);
            if (v < 0) {
                n += emit('-');
                n += put_uint((uint32_t)(-(v + 1)) + 1u, 10u, 0);
            } else {
                n += put_uint((uint32_t)v, 10u, 0);
            }
            break;
        }
        case 'u':
            n += put_uint(is_long ? (uint32_t)va_arg(ap, unsigned long)
                                  : va_arg(ap, unsigned),
                          10u, 0);
            break;
        case 'x':
            n += put_uint(is_long ? (uint32_t)va_arg(ap, unsigned long)
                                  : va_arg(ap, unsigned),
                          16u, 0);
            break;
        case 'X':
            n += put_uint(is_long ? (uint32_t)va_arg(ap, unsigned long)
                                  : va_arg(ap, unsigned),
                          16u, 1);
            break;
        case '\0':
            p--;
            break;
        default:
            n += emit('%');
            n += emit(*p);
            break;
        }
    }
    va_end(ap);
    return n;
}
