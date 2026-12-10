#include <stddef.h>
#include <stdint.h>

#include "uart.h"

extern char _end;
extern char _estack;

int _write(int fd, char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) {
        yjr_uart_putc(buf[i]);
    }
    return len;
}

void *_sbrk(ptrdiff_t incr)
{
    static char *brk;
    static char *limit;
    if (brk == 0) {
        brk = &_end;
        /* 预留 2KB 栈；整型运算避免 &_estack 的 -Warray-bounds */
        limit = (char *)((uintptr_t)&_estack - 2048u);
    }
    char *prev = brk;
    if (brk + incr > limit) {
        return (void *)-1;
    }
    brk += incr;
    return prev;
}

/* newlib nosys 桩：显式实现，消除链接 “not implemented” 噪音 */
int _close(int fd) { (void)fd; return -1; }
int _fstat(int fd, void *st) { (void)fd; (void)st; return -1; }
int _isatty(int fd) { (void)fd; return 1; }
int _lseek(int fd, int off, int dir) { (void)fd; (void)off; (void)dir; return 0; }
int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; return 0; }
