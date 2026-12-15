cmake_minimum_required(VERSION 3.22)

# 根构建脚本：结构对齐 STM32CubeMX 生成工程（薄壳 + cmake/stm32cubemx/ 子目录）。
# 本项目不生成 .ioc（见 docs/todo.md §3），本文件与 cmake/stm32cubemx/CMakeLists.txt 手写维护。

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

set(CMAKE_PROJECT_NAME yuj-rx)
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

enable_language(C ASM)

add_executable(${CMAKE_PROJECT_NAME})

# 公共协议库（源码级相对路径，单向依赖 common ← rx）
set(YUJ_COMMON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../yuj-common ${CMAKE_CURRENT_BINARY_DIR}/yuj-common)
target_compile_options(yuj-common PRIVATE -mcpu=cortex-m3 -mthumb -O2 -g)

# Cube 初始化/中断/HAL 源（手写的“生成区等价物”）
add_subdirectory(cmake/stm32cubemx)

# 用户业务与器件驱动
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    App/Src/link.c
    App/Src/nrf24.c
    App/Src/pwm.c
    App/Src/flashcfg.c
    App/Src/console.c
    App/Src/app.c
    App/Src/timebase.c)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    App/Inc)

# 自有代码严格告警；vendored ST 源码在子目录中单独 -w
target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Wextra -Werror>)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
    yuj-common)

# 交付产物：bin（st-flash 等）与 hex（地址内嵌，CubeProgrammer/产线）
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND arm-none-eabi-objcopy -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.bin
    COMMAND arm-none-eabi-objcopy -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
            ${CMAKE_CURRENT_BINARY_DIR}/yuj-rx.hex
    COMMAND arm-none-eabi-size $<TARGET_FILE:${CMAKE_PROJECT_NAME}>)
