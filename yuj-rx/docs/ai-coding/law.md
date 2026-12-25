# yuj-rx 模块规范 - law.md

> 只写本模块增补，总规范见 [../../../docs/ai-coding/law.md](../../../docs/ai-coding/law.md)。

## 1. 裸机架构（前后台）

| 规定 | 说明 |
|---|---|
| 结构 | 主循环（后台）+ 中断（前台），**无 RTOS**——20KB RAM 与确定性优先 |
| 前台纪律 | ISR 只置标志/写缓冲，禁阻塞禁打印，快进快出；USART1 RX 中断只读 DR 入 128B 环形缓冲（顺带清 ORE），解析/回显在主循环 |
| 共享变量 | ISR 与主循环共享的一律 `volatile` + 短临界区（`__disable_irq()`） |
| 看门狗 | IWDG 必开，主循环喂狗位置即「系统存活」语义 |

## 2. PWM 输出（定时器）

| 规定 | 说明 |
|---|---|
| 通道 | 8× 独立硬件 PWM，50/333Hz 可配，1000–2000µs（禁软件 bit-bang） |
| 原子生效 | 通道值更新走预装载影子寄存器，**同帧原子生效**，杜绝半新半旧 |
| 更新时机 | 收到控制帧 → 立即更新（协议 t=0 语义），不等主循环轮询 |

## 3. 链路时序

| 规定 | 说明 |
|---|---|
| 应答窗口 | 遥测帧在收到控制帧后**固定窗口**内发出（t≈0.5ms）；全程禁 malloc |
| failsafe | 500ms（可配）无有效帧 → 输出预设值；判定放定时器中断计数，不依赖主循环健康 |
| 上电 | 未收到有效信号前**不输出** |

## 4. Flash 保存

| 规定 | 说明 |
|---|---|
| 内容 | 绑定信息（地址+跳频种子）、failsafe 配置（遥控端下发） |
| 位置 | Flash **末页**专用，与固件镜像隔离 |
| 策略 | 只在配置变化时写（阶段一末页单槽覆盖；环形磨损均衡留作扩展），**禁止每链路周期写** |
| 结构 | magic + CRC + 版本，坏则丢弃回默认安全值 |

## 5. 工程框架（STM32CubeF1 HAL + CMake）

> 总规范只要求「模块内结构自定」，本节是 rx 的具体落地。

| 规定 | 说明 |
|---|---|
| 布局 | 对齐 CubeMX CMake 工程：`Core/`（CubeMX 生成：`main.c` + `gpio.c`/`spi.c`/`usart.c`/`tim.c`/`iwdg.c` + `stm32f1xx_it.c`/`*_hal_msp.c`/`sysmem.c`/`syscalls.c`/`system_stm32f1xx.c`）、`Drivers/`、根目录 `startup_stm32f103xb.s` + `STM32F103xx_FLASH.ld`、`cmake/`（工具链 + Cube 源清单）；**`App/` 全部手写**（`app.c` 业务入口、驱动），不参与生成 |
| 配置真源 | `.ioc`（入库）；`Core/`/`Drivers/` 由 CubeMX 生成；引脚标签宏在 `Core/Inc/main.h` |
| CubeMX | 改接线/外设时重生成 `Core/`+`Drivers/`（每外设一对 .c/.h）；业务只在 `main.c`/`stm32f1xx_it.c` 的 USER CODE 槽接入，全部放 `App/`；日常构建不依赖 CubeMX |
| 抽象 | 外设一律用 HAL API，**App 禁止直接操作寄存器**；LL 仅在实测证明必要处使用并评审 |
| 中断 | 全部集中 `stm32f1xx_it.c`；业务 ISR 只调置标志/入缓冲函数（如 `yjr_console_rx_isr`），快进快出 |
| 驱动版本 | CubeF1 **v1.8.7**（hal_driver v1.1.10 / cmsis_device_f1 v4.3.5 / cmsis_core v5.9.0），源码入库，升级走 PR |
| 构建 | CMake + Ninja，预设 `Debug`/`Release`（`cmake/gcc-arm-none-eabi.cmake`），产物 `yuj-rx.elf/.bin/.hex/.map` |
| 格式化 | **只对 `App/` 手写代码跑 clang-format**（仓库根 `.clang-format`）；CubeMX 生成区（`Core/`、`Drivers/`、`cmake/` 生成文件、`.ioc`）保持生成原样，不格式化/不重排，重生成不产生无意义 diff |

## 6. 术语与关键词（本模块）

> 只列 yuj-rx 专属；跨模块术语（遥控端/接收端、主站/从站、上行/下行、通道、节拍、链路、状态/事件/快照、符号前缀）见[总规范 §6](../../../docs/ai-coding/law.md)。

| 术语 | 统一用法 | 禁止 / 易混 |
|---|---|---|
| PWM 通道 | 8 路独立硬件 PWM，1000–2000µs，50/333Hz | 与「控制帧通道」混称而不编号 |
| 输出模式 | 50/333Hz 与 SBUS 开关的配置项 | 与「双模供电」混用 |
| 双模供电 | 舵机轨取电 / 2S 直供（肖特基合流） | 与「输出模式」混用 |
| failsafe 执行 | **接收机侧**执行：500ms 无有效帧 → 逐通道预设值 | 说成遥控端执行 |
| 绑定键 | 上电 5s 内按住进配对 | 与电源键/复位键混用 |
| 链路 LED | PWR 绿（上电）/ LINK 蓝（慢闪搜寻、常亮锁定、快闪绑定、双闪 failsafe） | 用「状态灯」不区分 |
| 串口×2 | UART1 飞控、UART2 GPS 等（遥测回传） | 与 H1/H2 排针混称 |
