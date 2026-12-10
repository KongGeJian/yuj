cmake_minimum_required(VERSION 3.20)
project(yuj-rx C)

set(YJR_MCU_FLAGS -mcpu=cortex-m3 -mthumb)

add_executable(yuj-rx.elf
    src/startup.c
    src/syscalls.c
    src/clk.c
    src/uart.c
    src/iwdg.c
    src/mini_printf.c
    src/main.c)

target_include_directories(yuj-rx.elf PRIVATE include)
target_compile_options(yuj-rx.elf PRIVATE
    ${YJR_MCU_FLAGS} -O2 -g -ffreestanding -fno-common -Wall -Wextra -Werror)
target_link_options(yuj-rx.elf PRIVATE
    ${YJR_MCU_FLAGS}
    -T${CMAKE_CURRENT_SOURCE_DIR}/linker/stm32f103c8.ld
    # 本机 arm-none-eabi-gcc 为 --without-headers（无 newlib），故不链 libc；
    # printf 由 src/mini_printf.c 自实现，仅需 libgcc 的除法辅助例程。
    -nostdlib
    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.map)
target_link_libraries(yuj-rx.elf PRIVATE gcc)

add_custom_command(TARGET yuj-rx.elf POST_BUILD
    COMMAND arm-none-eabi-objcopy -O binary $<TARGET_FILE:yuj-rx.elf>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.bin
    COMMAND arm-none-eabi-size $<TARGET_FILE:yuj-rx.elf>)
