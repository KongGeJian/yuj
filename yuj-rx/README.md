# 接收机嵌入式软件（STM32F103C8T6）

STM32CubeF1 HAL + CMake。2.4GHz nRF24 TDMA 从站，4ms 应答拍、8 路 PWM 输出、failsafe 执行。

> 原型阶段用 Blue Pill + E01 面包板验证链路

## 1. 环境清单

- 主控芯片：STM32F103C8T6（Cortex-M3，64KB Flash / 20KB RAM）
- 驱动框架：STM32CubeF1 v1.8.7（HAL 为主，LL 按需；源码已入库 `Drivers/`）
- 工具链：STM32CubeCLT（GCC 14.3 带 newlib + Programmer/GDB Server）+ brew `cmake`/`ninja`（与 yuj-core 共用）
- 烧录/调试：STM32CubeCLT 自带 `STM32_Programmer_CLI` + `ST-LINK_gdbserver`（不装 GUI；不装 stlink）
- 运行环境：无 RTOS（前后台裸机）；newlib-nano
- 配置（可选）：STM32CubeMX 维护 `.ioc`（不参与构建）

## 2. 项目架构 & 结构

> 详参：[工程骨架](docs/project-skeleton.md) §2

```text
yuj-rx/
├── CMakeLists.txt / CMakePresets.json   # 根构建脚本 + Debug/Release 预设
├── yuj-rx.ioc                          # CubeMX 配置真源（按需重生成 Core/Drivers）
├── cmake/       # gcc-arm-none-eabi.cmake（工具链）+ stm32cubemx/（Cube 源清单）+ starm-clang（备用，未用）
├── startup_stm32f103xb.s                # ST 官方启动文件
├── STM32F103xx_FLASH.ld               # 链接脚本：63K Flash（末页 1K 留配置）+ 20K RAM
├── Core/        # CubeMX 生成区：main（USER CODE 槽）/gpio/spi/usart/tim/iwdg/it/hal_msp/sysmem/syscalls/system
├── Drivers/     # CubeMX 复制的 CubeF1：CMSIS 必要头 + HAL 全量源码（编译 16 个模块）
├── App/         # 手写业务与器件驱动（app.c/timebase/link/nrf24/pwm/flashcfg/console）
└── docs/
```

| 层 | 内容 | 规则 |
|---|---|---|
| 初始化/中断（`Core/`） | `MX_*_Init`、`stm32f1xx_it.c`、MSP 时钟；业务入口 `USER CODE 槽`（`app_init`/`app_loop`） | 只经 HAL；业务 ISR 只置标志 |
| 器件驱动（`App/`） | `nrf24`（SPI1 9MHz）、`pwm`（TIM2/4）、`flashcfg`（FLASH 末页）、`console`（UART1） | 只用 HAL API 与 `main.h` 句柄，不碰寄存器 |
| 业务（`App/`） | `app.c` 入口与主循环、`timebase`（DWT/ms）、`link`：4ms 拍收帧/心跳、绑定、failsafe、追信道/扫频 | 驱动 API + `yuj-common` 协议 |

依赖单向：`yuj-common ← yuj-rx`（铁律）；调用方向 `main → App → HAL → 寄存器`。

## 3. 开发环境 & 运行

> 环境安装、接线与排障见 [快速开始](docs/getting-started.md)，本节只列日常命令。

前置：工具链（`arm-none-eabi-gcc`/`cmake`/`ninja`/`STM32_Programmer_CLI`）在 PATH 中，安装见 [getting-started](docs/getting-started.md) §3（macOS 与 Windows 同一方案）。以下命令在**仓库根目录**执行：

```bash
cd yuj-rx
cmake --preset Debug
cmake --build --preset Debug          # 交付/体积敏感用 --preset Release
STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.hex -rst
```

串口 115200 8N1：VS Code Serial Monitor（macOS `/dev/cu.usbserial-*`，Windows `COMx`）或终端工具，详见 getting-started §7。

串口命令（115200 8N1）：

| 命令 | 作用 |
|---|---|
| `stat` | 打印 uptime（`rx alive, ms=...`） |
| `pwm <1-8> <us>` | 单路脉宽（µs 越界钳位 1000–2000）；通道非法打印 usage |
| `pwm all <us>` | 8 路统一设置 |
| `radio` | nRF24 STATUS/CONFIG/RF_CH 自检 |

## 4. 系统详设

> 详参：[软件系统详设](docs/system-design.md)
