#include <stddef.h>

#include "uart.h"

int _write(int fd, const char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) {
        yjr_uart_putc(buf[i]);
    }
    return len;
}

void *_sbrk(ptrdiff_t incr)
{
    extern char _end;
    static char *brk;
    if (brk == 0) {
        brk = &_end;
    }
    char *prev = brk;
    brk += incr;
    return prev;
}
