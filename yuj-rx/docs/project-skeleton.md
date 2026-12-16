# 工程骨架 - project-skeleton.md

> **Scope**：yuj-rx 工程结构与构建基线——版本、目录、构建原理、依赖纪律、质量线。
> **约束**：固件详设见 [system-design.md](system-design.md)；安装/烧录见 [getting-started.md](getting-started.md)；接线见 [prototype-wiring.md](prototype-wiring.md)。

## 1. 版本基线

| 组件 | 版本 | 约束 / 依据 |
|---|---|---|
| 编译工具链 | Arm GNU Toolchain **≥ 13.2（必须含 newlib）** | **STM32CubeCLT**（Windows/macOS 均支持）内置（macOS 在 `/opt/ST`）；CMake/Ninja 用 brew 版（与 core 共用） |
| 构建 | **CMake ≥ 3.22 + Ninja** | `CMakePresets.json` 预设 `Debug`/`Release`（两平台同命令）；CubeCLT 新版内含（缺则单独装） |
| 烧录/调试服务 | `STM32_Programmer_CLI` + `ST-LINK_gdbserver` | CubeCLT 自带；GUI 版不安装 |
| RTOS | **无** | 前后台裸机（[law §1](ai-coding/law.md)）；20KB RAM 与确定性优先 |
| 驱动框架 | **STM32CubeF1 v1.8.7**（HAL 为主，LL 按需） | ST 官方；HAL 驱动 BSD-3-Clause、CMSIS device Apache-2.0 |
| Cube 组件版本 | hal_driver **v1.1.10** / cmsis_device_f1 **v4.3.5** / cmsis_core **v5.9.0** | 版本钉死，`Drivers/` 源码入库，离线可构建；**CMSIS Include 为必要头（21 个）**，**HAL 为全量源码**（仅当前 16 个模块参与编译，便于后续换外设免重拷） |
| 配置工具 | STM32CubeMX | 维护 `.ioc`；改接线/外设时重生成 `Core/`+`Drivers/`，`App/` 手写不受影响；日常构建不依赖它 |
| 配置真源 | **`yuj-rx.ioc`（CubeMX 维护）+ 手写 `MX_*_Init`** | CubeMX 为**可选**工具：改接线/外设或新建工程时使用；生成代码只作对照，不覆盖手写 `Core/`；日常构建不依赖它 |
| 第三方固件 | newlib-nano（`nano.specs`） | 无其它依赖 |

## 2. 目录结构

> 布局对齐 STM32CubeMX 生成的 CMake 工程；差异见下表“本项目差异”。

```text
yuj-rx/
├── CMakeLists.txt          # 根构建脚本（标准薄壳）：用户源、严格告警、bin/hex 后处理
├── yuj-rx.ioc              # CubeMX 配置真源（按需重生成 Core/Drivers）
├── CMakePresets.json       # 预设 Debug / Release（Ninja + cmake/gcc-arm-none-eabi.cmake）
├── cmake/
│   ├── gcc-arm-none-eabi.cmake    # GCC 工具链配置（CubeMX 生成）
│   ├── starm-clang.cmake          # CubeMX 生成的备用工具链（未使用）
│   └── stm32cubemx/CMakeLists.txt # 手写的 Cube 源清单（初始化/中断/HAL/符号/包含）
├── startup_stm32f103xb.s          # ST 官方启动文件（根目录，CubeMX 约定）
├── STM32F103xx_FLASH.ld         # 链接脚本：63K Flash（末页 1K 留配置）+ 20K RAM
├── Core/                   # CubeMX 生成区（当前按生成风格手写）
│   ├── Inc/                # main.h（句柄/引脚）、gpio.h、spi.h、usart.h、tim.h、iwdg.h、
│   │                       # stm32f1xx_hal_conf.h、stm32f1xx_it.h
│   └── Src/                # main.c（MX_*_Init + USER CODE 槽：app_init/app_loop）、
│                           # gpio.c/spi.c/usart.c/tim.c/iwdg.c（每外设一对 .c/.h）、
│                           # stm32f1xx_it.c、stm32f1xx_hal_msp.c、sysmem.c、syscalls.c、
│                           # system_stm32f1xx.c
├── App/                    # 手写业务与器件驱动（不参与 CubeMX 生成）
│   ├── Inc/                # app/timebase/link/nrf24/pwm/flashcfg/console/yjr_irq
│   └── Src/
├── Drivers/                # vendored STM32CubeF1：CMSIS + STM32F1xx_HAL_Driver（仅用到的模块）
├── docs/                   # 本目录文档 + ai-coding/law.md
└── build/<Debug|Release>/  # 产物，不入库（.gitignore）
```

| 层 | 位置 | 规则 |
|---|---|---|
| 外设初始化 | `Core/Src/main.c` 的 `MX_*_Init`、`gpio.c`、`*_hal_msp.c` | CubeMX 生成区；业务只经 `main.c` 的 USER CODE 槽调用 `app_init()`/`app_loop()` |
| 中断 | `Core/Src/stm32f1xx_it.c` | 业务 ISR 只调 `yjr_link_tick_1ms()` 之类置标志函数 |
| 器件驱动/业务 | `App/`（`app.c` 入口 + 各驱动） | 手写；只用 HAL API 与 `main.h` 句柄，**不直接操作寄存器**（law §5） |

| 在生成基线上的差异（有意识修改，重生成后需恢复） | 原因 |
|---|---|
| `.ioc` + CubeMX 生成 `Core/`/`Drivers/`（每外设一对 .c/.h）；`App/` 手写；`main.c`/`stm32f1xx_it.c` 用 USER CODE 槽接入业务 | 业务与 Cube 生成物分离，重生成不丢业务 |
| `App/` 独立目录 | 业务与器件驱动不混入 `Core/Src`，边界清晰 |
| `Debug`/`Release` 双预设 | 对齐 CubeMX；交付用 Release（`-Os`） |
| 根 CMake 用户区：`App/` 源 + `yuj-common` + App 源 `-Wextra -Werror` + bin/hex | 业务与严格告警；现场烧录/产线需要 bin/hex（CubeMX 默认只有 elf） |
| `main.c`/`stm32f1xx_it.c` 的 USER CODE 槽接入 `app_init/app_loop`、`yjr_link_tick_1ms` | 业务入口与 1ms failsafe 判定 |

## 3. 构建原理

```text
CMakePresets（Debug|Release）→ CMake + Ninja → yuj-rx.elf → objcopy → .bin/.hex（+ .map）
```

| 环节 | 实现 |
|---|---|
| 工具链文件 | `cmake/gcc-arm-none-eabi.cmake`（`Generic`/`arm`，试编译按静态库处理） |
| 编译选项 | `-mcpu=cortex-m3 -mthumb -Wall -fdata-sections -ffunction-sections`；Debug `-O0 -g3`、Release `-Os -g0`；**仅 `App/` 源另加 `-Wextra -Werror`**（CubeMX 生成源保持 `-Wall`） |
| 链接脚本 | `STM32F103xx_FLASH.ld`：Flash **63K** @ `0x08000000`（末页 1K 留 flashcfg）、RAM 20K @ `0x20000000`；ST 启动文件向量表置于 `.isr_vector` |
| C 库 | `nano.specs`；`syscalls.c` 提供 `_write` 等系统调用，`sysmem.c` 提供 `_sbrk`（堆上限 = `_Min_Stack_Size` 之下的空间）；运行时**不使用堆**（链路禁 malloc） |
| 内存报告 | `-Wl,--print-memory-usage`（每次链接打印 FLASH/RAM 占比） |
| 裁剪 | `-Wl,--gc-sections`，未引用段不占镜像 |

## 4. 依赖纪律

| 项 | 规定 |
|---|---|
| STM32CubeF1 | `Drivers/` 为 CubeMX 复制版：CMSIS 仅必要头，HAL 全量源码（编译清单 16 个模块）；新增外设时只改编译清单，不动 Drivers 目录；升版本走 PR |
| `yuj-common` | `add_subdirectory(../yuj-common)` + `YUJ_COMMON_BUILD_TESTS=OFF`（交叉编译不需要 Host 单测），链接 `yuj-common` |
| 依赖方向 | **单向 `common ← rx`**（[总规范 §2](../../docs/ai-coding/law.md)），rx 不得反向提供接口 |
| 协议版本 | `YJ_PROTOCOL_VERSION` 由 common 定义，rx 侧 `_Static_assert`，不一致**构建失败**（[protocol §7](../../docs/protocol.md)） |

## 5. 质量线

| 项 | 做法 |
|---|---|
| 编译告警 | `-Wall`（生成区）+ `-Wextra -Werror`（仅 `App/`），零告警入库 |
| 格式化 | 仅 `App/` 跑 clang-format；生成区保持原样（见 law §5） |
| Host 单测 | 协议逻辑全部在 yuj-common（Host + CTest）；rx 侧不建 Host 测试 |
| 上板冒烟 | 心跳 + `radio` + `pwm` 三命令，清单见 [system-design §7](system-design.md) |
| 体积 | 当前：Debug text **29.1KB** / Release **20.8KB**，bss **3.6KB**（含链接脚本保留的 0x200 堆 + 0x800 栈）；63KB Flash / 20KB RAM 上限，每次链接打印占比 |
| 版本纪律 | 协议版本双端断言；模块版本独立演进 |
