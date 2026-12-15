#include <stddef.h>
#include <stdint.h>

extern int __io_putchar(int ch);

int _write(int fd, char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) {
        (void)__io_putchar(buf[i]);
    }
    return len;
}

/* newlib 系统调用桩：显式实现，消除链接 “not implemented” 噪音 */
int _close(int fd) { (void)fd; return -1; }
int _fstat(int fd, void *st) { (void)fd; (void)st; return -1; }
int _isatty(int fd) { (void)fd; return 1; }
int _lseek(int fd, int off, int dir) { (void)fd; (void)off; (void)dir; return 0; }
int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; return 0; }
