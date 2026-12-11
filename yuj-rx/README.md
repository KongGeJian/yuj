# 接收机嵌入式软件（STM32F103C8T6）

STM32CubeF1 HAL + CMake。2.4GHz nRF24 TDMA 从站，4ms 应答拍、8 路 PWM 输出、failsafe 执行。

> 原型阶段用 Blue Pill + E01 面包板验证链路

## 1. 环境清单

- 主控芯片：STM32F103C8T6（Cortex-M3，64KB Flash / 20KB RAM）
- 驱动框架：STM32CubeF1 v1.8.7（HAL 为主，LL 按需；源码已入库 `Drivers/`）
- 工具链：Arm GNU Toolchain 13.2.1（`arm-gcc-bin@13`）+ CMake ≥ 3.20
- 烧录：stlink（`st-flash`）
- 运行环境：无 RTOS（前后台裸机）；newlib-nano + nosys

## 2. 项目架构 & 结构

> 详参：[工程骨架](docs/project-skeleton.md) §2

```text
yuj-rx/
├── docs/        # 文档库
├── Core/        # CubeMX 生成区：main.c（MX_*_Init + 主循环）、stm32f1xx_it.c、
│                # stm32f1xx_hal_msp.c、syscalls.c、timebase.c、Startup/（ST 官方启动文件）
├── Drivers/     # vendored STM32CubeF1：CMSIS + STM32F1xx_HAL_Driver（仅用到的模块）
├── App/         # 业务与器件驱动（不参与 CubeMX 生成）
├── linker/      # 链接脚本：63K Flash（末页 1K 留配置区）+ 20K RAM
└── docs/
```

| 层 | 内容 | 规则 |
|---|---|---|
| 初始化/中断（`Core/`） | `MX_*_Init`、`stm32f1xx_it.c`、MSP 时钟、时基 | 只经 HAL；业务 ISR 只置标志 |
| 器件驱动（`App/`） | `nrf24`（SPI1 9MHz）、`pwm`（TIM2/4）、`flashcfg`（FLASH 末页）、`console`（UART1） | 只用 HAL API 与 `main.h` 句柄，不碰寄存器 |
| 业务（`App/`） | `link`：4ms 拍收帧/心跳、绑定、failsafe、追信道/扫频 | 驱动 API + `yuj-common` 协议 |

依赖单向：`yuj-common ← yuj-rx`（铁律）；调用方向 `main → App → HAL → 寄存器`。

## 3. 开发环境 & 运行

> 环境安装、接线与排障见 [快速开始](docs/getting-started.md)，本节只列日常命令。

以下命令在**仓库根目录**执行：

```bash
cd yuj-rx
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=arm-none-eabi.cmake
cmake --build build
st-flash write build/yuj-rx.bin 0x08000000   # 或: st-flash --format ihex write build/yuj-rx.hex
st-flash reset
ls /dev/cu.usbserial* 2>/dev/null || echo "no device"   # 先确认设备名（可能列出多个）
screen /dev/cu.usbserial-XXXX 115200   # 退出：Ctrl-A 然后 K
```

串口命令（115200 8N1）：

| 命令 | 作用 |
|---|---|
| `stat` | 打印 uptime（`rx alive, ms=...`） |
| `pwm <1-8> <us>` | 单路脉宽（µs 越界钳位 1000–2000）；通道非法打印 usage |
| `pwm all <us>` | 8 路统一设置 |
| `radio` | nRF24 STATUS/CONFIG/RF_CH 自检 |

## 4. 系统详设

> 详参：[软件系统详设](docs/system-design.md)
