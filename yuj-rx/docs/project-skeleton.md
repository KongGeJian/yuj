# 工程骨架 - project-skeleton.md

> **Scope**：yuj-rx 工程结构与构建基线——版本、目录、构建原理、依赖纪律、质量线、里程碑。
> **约束**：固件详设见 [system-design.md](system-design.md)；安装/烧录见 [getting-started.md](getting-started.md)；接线见 [prototype-wiring.md](prototype-wiring.md)。

## 1. 版本基线

| 组件 | 版本 | 约束 / 依据 |
|---|---|---|
| Arm GNU Toolchain | 13.2.1（`arm-gcc-bin@13`） | **必须含 newlib**（`nano.specs`）；安装见 getting-started §2 |
| CMake | ≥ 3.20 | `CMakeLists.txt` 的 `cmake_minimum_required` |
| stlink（st-flash） | 1.9（≥ 1.7 可用） | 烧录 |
| RTOS | **无** | 前后台裸机（[law §1](ai-coding/law.md)）；20KB RAM 与确定性优先 |
| HAL / CMSIS | **无** | 直接操作寄存器（`include/rx_hw.h`） |
| 第三方固件 | **零** | 仅 newlib-nano + nosys 桩 |

## 2. 目录结构

```text
yuj-rx/
├── CMakeLists.txt          # 构建入口：源文件、编译/链接选项、bin 后处理
├── arm-none-eabi.cmake     # 交叉工具链文件
├── src/
│   ├── startup.c           # 向量表、复位入口、.data/.bss 初始化
│   ├── syscalls.c          # _write → UART1；_sbrk + nosys 桩
│   ├── clk.c               # HSE→PLL 72MHz；SysTick 1ms 时基
│   ├── uart.c              # USART1 115200 8N1
│   ├── iwdg.c              # IWDG ≈1s
│   ├── pwm.c               # TIM2/TIM4 8 路 50Hz
│   ├── nrf24.c             # SPI1 9MHz + 寄存器自检
│   └── main.c              # 初始化顺序、命令控制台、心跳
├── include/                # rx_hw.h（外设基址/寄存器）+ 各模块头
├── linker/stm32f103c8.ld   # 64K Flash / 20K RAM
├── docs/                   # 本目录文档 + ai-coding/law.md
└── build/                  # 产物，不入库（.gitignore）
```

## 3. 构建原理

```text
arm-none-eabi.cmake → CMake → yuj-rx.elf → objcopy → yuj-rx.bin（+ yuj-rx.map）
```

| 环节 | 实现 |
|---|---|
| 工具链文件 | `Generic` / `arm`，`arm-none-eabi-gcc`，试编译按静态库处理 |
| 编译选项 | `-mcpu=cortex-m3 -mthumb -O2 -g -ffreestanding -fno-common -Wall -Wextra -Werror` |
| 链接脚本 | Flash 64K @ `0x08000000`、RAM 20K @ `0x20000000`；`.isr_vector` 置于 Flash 起始 |
| C 库 | `-nostartfiles`（自有 startup）+ `nano.specs`（newlib-nano）+ `nosys.specs`（系统调用桩） |
| 输出路径 | `_write` → UART1；`_sbrk` 预留 2KB 栈；运行时**不使用堆**（链路禁 malloc） |
| 裁剪 | `-Wl,--gc-sections`，未引用段不占镜像 |

## 4. 依赖纪律

| 项 | 规定 |
|---|---|
| 当前 | **零第三方固件**；只依赖工具链自带 newlib |
| P3 起引入 `yuj-common` | `add_subdirectory(../yuj-common)` + `YUJ_COMMON_BUILD_TESTS=OFF`（交叉编译不需要 Host 单测），链接 `yuj-common` |
| 依赖方向 | **单向 `common ← rx`**（[总规范 §2](../../docs/ai-coding/law.md)），rx 不得反向提供接口 |
| 协议版本 | `YJ_PROTOCOL_VERSION` 由 common 定义，rx 侧 `_Static_assert`，不一致**构建失败**（[protocol §7](../../docs/protocol.md)） |

## 5. 质量线

| 项 | 做法 |
|---|---|
| 编译告警 | `-Wall -Wextra -Werror`，零告警入库 |
| Host 单测 | 协议逻辑全部在 yuj-common（Host + CTest）；rx 侧不建 Host 测试 |
| 上板冒烟 | 心跳 + `radio` + `pwm` 三命令，清单见 [system-design §7](system-design.md) |
| 版本纪律 | 协议版本双端断言；模块版本独立演进 |

## 6. 里程碑

> 阶段 ID 定义：**P1 协议库（yuj-common）；P2 rx 骨架；P3 链路最小闭环（rx 从机 + core 主站）；P4 遥测/LQ/跳频；P5 failsafe + 绑定。**

| 段 | 内容 | 验收 |
|---|---|---|
| M1 构建骨架（P2 Task1） | 工具链 / 链接脚本 / 时钟 / UART / IWDG / 心跳 | `cmake --build build` 通过；上电出 boot banner + 1s 心跳 |
| M2 PWM + 命令（P2 Task2） | TIM2/TIM4 8 路 50Hz + 串口命令 | `pwm` / `pwm all` 生效，8 路同帧更新 |
| M3 nRF24 SPI（P2 Task3） | SPI1 + 寄存器自检 | `radio` 读到复位默认值（STATUS=0x0E、CONFIG=0x08、RF_CH=0x02） |
| M4 链路从站（P3–P5） | 绑定 / 4ms 跳频 / 遥测 / failsafe（设计态） | 遥控终端整机板 + 接收机原型（PRD §4 #1–#3） |
