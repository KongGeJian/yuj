#pragma once

#include <stddef.h>

/*
 * 最小 stdio 垫片：本机 Homebrew arm-none-eabi-gcc 为 --without-headers 构建，
 * 不含 newlib。这里只提供调试控制台所需的 printf（实现见 src/mini_printf.c）。
 * 若后续换成完整 GNU Arm toolchain，可删除本文件与 mini_printf.c，回退 newlib。
 */

int printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
