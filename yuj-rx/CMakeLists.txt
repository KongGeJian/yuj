cmake_minimum_required(VERSION 3.20)
project(yuj-rx C ASM)

set(YJR_MCU_FLAGS -mcpu=cortex-m3 -mthumb)

set(YUJ_COMMON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../yuj-common
                 ${CMAKE_CURRENT_BINARY_DIR}/yuj-common)

# 父工程 flag 不会自动下传子工程；不补则编成 ARMv4T（ARM 模式），Cortex-M3 无法执行
target_compile_options(yuj-common PRIVATE ${YJR_MCU_FLAGS} -O2 -g)

# --- STM32CubeF1 HAL（vendored，版本见 docs/project-skeleton.md）---
set(YJR_HAL_SRC
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_cortex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_dma.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_exti.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_iwdg.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pwr.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_spi.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_tim.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_tim_ex.c
    Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_uart.c)

set(YJR_CUBE_SRC
    ${YJR_HAL_SRC}
    Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/system_stm32f1xx.c)

add_executable(yuj-rx.elf
    Core/Startup/startup_stm32f103xb.s
    Core/Src/main.c
    Core/Src/stm32f1xx_it.c
    Core/Src/stm32f1xx_hal_msp.c
    Core/Src/syscalls.c
    Core/Src/timebase.c
    ${YJR_CUBE_SRC}
    App/Src/link.c
    App/Src/nrf24.c
    App/Src/pwm.c
    App/Src/flashcfg.c
    App/Src/console.c)

target_include_directories(yuj-rx.elf PRIVATE
    Core/Inc
    App/Inc
    Drivers/CMSIS/Include
    Drivers/CMSIS/Device/ST/STM32F1xx/Include
    Drivers/STM32F1xx_HAL_Driver/Inc)

target_compile_definitions(yuj-rx.elf PRIVATE USE_HAL_DRIVER STM32F103xB)

target_link_libraries(yuj-rx.elf PRIVATE yuj-common)

# 自有代码：严格告警；vendored ST 代码不参与 -Werror（上游并非零告警）
target_compile_options(yuj-rx.elf PRIVATE
    $<$<COMPILE_LANGUAGE:ASM>:${YJR_MCU_FLAGS}>
    ${YJR_MCU_FLAGS} -O2 -g -ffreestanding -fno-common -ffunction-sections -fdata-sections
    -Wall -Wextra -Werror)
set_source_files_properties(${YJR_CUBE_SRC} PROPERTIES COMPILE_OPTIONS "-w")

target_link_options(yuj-rx.elf PRIVATE
    ${YJR_MCU_FLAGS}
    -T${CMAKE_CURRENT_SOURCE_DIR}/linker/stm32f103c8.ld
    # 完整 GNU Arm toolchain 的 newlib：printf 走 libc_nano，
    # _write/_sbrk 由 Core/Src/syscalls.c 提供，系统调用桩用 nosys。
    -nostartfiles -specs=nano.specs -specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.map)

add_custom_command(TARGET yuj-rx.elf POST_BUILD
    COMMAND arm-none-eabi-objcopy -O binary $<TARGET_FILE:yuj-rx.elf>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.bin
    COMMAND arm-none-eabi-objcopy -O ihex $<TARGET_FILE:yuj-rx.elf>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.hex
    COMMAND arm-none-eabi-size $<TARGET_FILE:yuj-rx.elf>)
