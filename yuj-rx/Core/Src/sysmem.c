/* sysmem.c —— newlib 堆（_sbrk）实现，结构对齐 STM32CubeMX 生成版本。
 * 运行时禁止 malloc（链路实时路径禁令），此文件只保证 C 库链接完整。 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

static uint8_t *s_heap_end = NULL;

void *_sbrk(ptrdiff_t incr)
{
    extern uint8_t _end;             /* 链接脚本：.bss 结束 */
    extern uint8_t _estack;          /* 链接脚本：RAM 顶 */
    extern uint32_t _Min_Stack_Size; /* 链接脚本：保留栈大小 */

    const uint32_t stack_limit = (uint32_t)&_estack - (uint32_t)&_Min_Stack_Size;
    uint8_t *max_heap = (uint8_t *)stack_limit;

    if (s_heap_end == NULL) {
        s_heap_end = &_end;
    }
    if (s_heap_end + incr > max_heap) {
        errno = ENOMEM;
        return (void *)-1;
    }
    uint8_t *prev = s_heap_end;
    s_heap_end += incr;
    return (void *)prev;
}
