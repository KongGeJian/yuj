cmake_minimum_required(VERSION 3.20)
project(yuj-rx C)

set(YJR_MCU_FLAGS -mcpu=cortex-m3 -mthumb)

set(YUJ_COMMON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../yuj-common
                 ${CMAKE_CURRENT_BINARY_DIR}/yuj-common)

# 父工程 flag 不会自动下传子工程；不补则编成 ARMv4T（ARM 模式），Cortex-M3 无法执行
target_compile_options(yuj-common PRIVATE ${YJR_MCU_FLAGS} -O2 -g)

add_executable(yuj-rx.elf
    src/startup.c
    src/syscalls.c
    src/clk.c
    src/uart.c
    src/iwdg.c
    src/pwm.c
    src/flashcfg.c
    src/nrf24.c
    src/link.c
    src/main.c)

target_include_directories(yuj-rx.elf PRIVATE include)
target_link_libraries(yuj-rx.elf PRIVATE yuj-common)
target_compile_options(yuj-rx.elf PRIVATE
    ${YJR_MCU_FLAGS} -O2 -g -ffreestanding -fno-common -ffunction-sections -fdata-sections
    -Wall -Wextra -Werror)
target_link_options(yuj-rx.elf PRIVATE
    ${YJR_MCU_FLAGS}
    -T${CMAKE_CURRENT_SOURCE_DIR}/linker/stm32f103c8.ld
    # 完整 GNU Arm toolchain 的 newlib：printf 走 libc_nano，
    # _write/_sbrk 由 src/syscalls.c 提供，系统调用桩用 nosys。
    -nostartfiles -specs=nano.specs -specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.map)

add_custom_command(TARGET yuj-rx.elf POST_BUILD
    COMMAND arm-none-eabi-objcopy -O binary $<TARGET_FILE:yuj-rx.elf>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.bin
    COMMAND arm-none-eabi-size $<TARGET_FILE:yuj-rx.elf>)
