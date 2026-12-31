# 固件详设 - system-design.md

> **Scope**：yuj-rx 固件架构级详设——运行时、4ms 时序、模块职责、failsafe 状态机、flash 布局、测试接缝、扩展点。
> **约束**：本文只写接收机侧固件决策；需求/协议/硬件参数以上层真源为准（下表），能从代码推导的实现细节不写。链路从机 P3–P5 已实现，joint 双板联调已验证。

## 1. 上位依据

| 真源 | 取用内容 |
|---|---|
| [PRD-stage-1.md §2.1 / §4](../../docs/prd/PRD-stage-1.md) | 链路范围、failsafe/绑定验收口径 |
| [protocol.md](../../docs/protocol.md) | 帧格式、4ms TDMA、FHSS、LQ、failsafe 参数、绑定流程 |
| [pcb.md §3](../../docs/pcb.md) | 接收机整机板设计要点：双模供电、PWR/LINK LED 语义、8 路输出接口、串口×2 |
| [ai-coding/law.md](ai-coding/law.md) | 裸机/中断/PWM/flash 增补与术语 |
| [prototype-wiring.md](prototype-wiring.md) | 原型引脚单一真源 |

## 2. 运行时（前后台）

| 上下文 | 职责 | 纪律 |
|---|---|---|
| 主循环 `app_loop()`（后台，`App/Src/app.c`） | 喂 IWDG、PC13 1s 翻转、链路轮询（收帧/追信道/扫频）、调用 `yjr_cli_poll()` | 只做非实时任务；**failsafe 判定不依赖主循环健康** |
| SysTick 1ms ISR | `HAL_IncTick` + `yjr_ms_now()`；failsafe 超时判定置标志（`yjr_link_tick_1ms`） | 只计数/置标志，不打印不阻塞 |
| µs 时基 | DWT `CYCCNT`（72 cycles/µs）扩展的单调 64 位微秒，`yjr_us_now()` | 主循环高频累计周期差，避免 59.65s 截断回绕 |
| nRF24 IRQ | 原型未接，轮询 STATUS；整机板可接 | 若启用：ISR 只置标志 |
| USART1 RX ISR | CLI 接收：读 SR/DR 入 128B 环形缓冲（顺带清 ORE） | ISR 不打印、不阻塞；主循环取字符与回显 |

- PWM 在收到控制帧时立即写入 CCR，预装载保证下个周期边界同帧生效；**SysTick 1ms 置 failsafe 标志，主循环应用预设**。
- 启动状态机：`app_init` 只做外设/日志初始化与 flashcfg/link 状态加载，完成后打印 ready；`app_loop` 先处于 `BOOT_WAIT`（5s 上电绑定窗，非阻塞判定 PB11，CLI 可交互），窗口内按下进绑定、超时按 flash 配置启动链路，随后进入 `RUN` 状态执行常规轮询。
- 现状：P2–P5 已实现；4ms 拍由主循环轮询 + 追信道/扫频维持（非定时器 ISR），已通过 joint 联调。

## 3. 4ms 一拍时序

1. **t=0**：主站控制帧到达，nRF24 硬件 CRC 通过。
2. **t≈0**：立即写 8 路 CCR，OCxPE 预装载保证下一周期边界**同帧生效**（无半新半旧）。
3. **t≈0.5ms**：固定窗口内应答遥测心跳（原型仅心跳帧；GPS/串口片按 [protocol §2.2](../../docs/protocol.md) 轮播，随整机板 UART2 落地）。
4. **t=4ms**：下一拍，按跳频表切换信道。

## 4. 模块职责

| 模块 | 职责 | 现状 |
|---|---|---|
| radio 从机 | 4ms 拍内收上行控制帧/发下行遥测；绑定交换地址+跳频种子；统计上行 LQ | **P3–P5 已实现**（`yjr_link_*`） |
| pwm 输出 | 8 路独立硬件 PWM，1000–2000µs，影子寄存器同帧生效；输出模式 50/333Hz 为配置项 | 已实现（`yjr_pwm_*`）；当前固定 50Hz，333Hz 随配置落地 |
| 串口调试 CLI / 日志 | `log`：USART1 收发（TX 1KB / RX 128B 中断环形缓冲）与 `LOGI` 日志宏；`cli`：终端交互、命令分发与实现、`link watch` 周期打印 | 已实现（`yjr_log_*` / `yjr_cli_*`），TX 非阻塞，与硬件解耦由 `app.c` 调度 |
| failsafe 执行（接收机侧） | 500ms（可配）无有效帧 → 逐通道预设值；**SysTick 1ms 置 failsafe 标志，主循环应用预设** | **P5 实现** |
| flash 配置 | 绑定地址+跳频种子+failsafe 配置持久化 | **P5 实现** |
| 串口×2 | 原型 UART1 串口调试 CLI（PA9/PA10）；整机板 UART1 飞控、UART2 GPS/遥测扩展（[pcb §3.3](../../docs/pcb.md)） | UART1 已实现；UART2 属整机板，P3–P5 原型不启用（PA2/PA3 原型为 PWM CH3/CH4） |

> **原型 vs 整机板**：P3–P5 链路验证在面包板原型（Blue Pill + E01）上完成，只有 **UART1 调试口、PC13 心跳 LED、PB11 绑定键（预留）**。PWR/LINK LED、整机板独立按键、UART2 均属[接收机整机板](../../docs/pcb.md)设计；阶段一仅面包板原型（[PRD §3](../../docs/prd/PRD-stage-1.md)），这些随 rx 整机板开发落地。

## 5. 指示灯与按键操作

### 5.1 指示灯

| 对象 | 状态 | 表现 |
|---|---|---|
| PC13（原型心跳 LED） | 正常运行 / 未绑定 / INIT | 1s 翻转（2s 周期） |
| | failsafe（LINKED 后 500ms 无有效帧） | 250ms 翻转（2Hz） |
| | 绑定模式 | 125ms 翻转（4Hz） |
| 整机板 PWR LED | 上电 | 绿常亮 |
| 整机板 LINK LED | 搜寻 / 链路锁定 / 绑定模式 / failsafe | 蓝慢闪 1Hz / 蓝常亮 / 蓝快闪 5Hz / 蓝双闪循环（详见 [pcb §3.2](../../docs/pcb.md)） |

### 5.2 按键操作（PB11 绑定键，低有效、内部上拉）

| 操作 | 行为 |
|---|---|
| 上电/复位后 5s 内按下（检测到低电平即进入） | 进入绑定模式：固定信道 `YJ_LINK_BIND_CH(0)` + 地址 `#YUJ#`，PC13 4Hz；30s 无有效握手交互自动退出，沿用原 flash 配置 |
| 任意时刻长按 ≥10s | 解除绑定：清除 Flash 中 `bound/addr/seed`（保留 failsafe 预设），回到未绑定/INIT（不接收控制帧、不输出）；串口日志 `PB11 long press: binding cleared` |
| 绑定模式中长按 ≥10s | 清除并退出绑定模式，回未绑定/INIT |

## 6. failsafe 状态机

```text
INIT ──有效帧──▶ LINKED ──500ms 无有效帧──▶ FAILSAFE
                    ▲                          │
                    └────────有效帧────────────┘
```

| 状态 | 进入条件 | PWM 输出 | LINK（整机板） |
|---|---|---|---|
| INIT | 上电/复位，未绑定或未收到有效帧 | **不输出**（不接收控制帧） | 慢闪（搜寻） |
| LINKED | 收到有效帧 | 按帧更新 | 常亮 |
| FAILSAFE | LINKED 后 500ms（可配）无有效帧 | 逐通道预设值 | 双闪 |

- LINK 颜色/闪烁频率与绑定键 5s 规则以 [pcb §3.2](../../docs/pcb.md)、law §6 术语为准；原型无 LINK LED，以 PC13 心跳指示存活。
- 超时判定在定时器中断计数，不依赖主循环健康；有效帧即恢复 LINKED。
- 预设值由遥控端按模型下发，断电由 flash 保存（§7）。
- INIT 不输出已实现（P5）：上电 CCER 门控关闭，收到首个有效控制帧后才放行。

## 7. Flash 布局

| 项 | 设计 |
|---|---|
| 区域 | Flash **末页 1KB @ `0x0800FC00`**（F103C8T6，页大小 1KB），与固件镜像隔离 |
| 内容 | 绑定地址、跳频种子、failsafe 配置（逐通道预设值 + 超时） |
| 结构 | magic + CRC + 版本；校验失败丢弃，回退默认安全值 |
| 写入 | **仅配置变化时写**（单槽覆盖写；配置变更频率极低，环形槽磨损均衡留作扩展）；禁每链路周期写 |

## 8. 测试接缝

| 层 | 接缝 |
|---|---|
| 协议逻辑（帧编解码/跳频/LQ/failsafe 参数） | 全部在 yuj-common，Host + CTest；rx 只调用，不重复实现 |
| 硬件 IO（PWM/SPI/UART/IWDG） | 裸机无 Host 单测，靠上板冒烟 |

上板冒烟清单（命令语义见 [cli.md](cli.md)）：

| # | 操作 | 期望 |
|---|---|---|
| 1 | 上电 | 串口 boot banner；PC13 1s 翻转；无默认周期打印 |
| 2 | `status` | 返回 uptime 与运行摘要（递增） |
| 3 | `radio` | STATUS=0x0E、CONFIG=0x0F（PRX）、RF_CH 在 2–121（链路已初始化后的当前信道） |
| 4 | `pwm ch all 1000` / `pwm ch 5 2000` | 8 路 / 单路输出对应脉宽，无半新半旧 |
| 5 | （P5）关闭主站 | 500ms 后各路进预设值；重启主站恢复（原型无 LINK LED，双闪指示随整机板落地；failsafe 属 P5 实现） |
| 6 | `pwm` | PSC=71、ARR=19999；CCR 随 `pwm ch` 命令变化；INIT 时 CCER=0（门控关） |
| 7 | `pwm gate on/off`（台架） | 开：8 路输出 50Hz/当前 CCR；关：恢复 INIT 不输出。**勿接电调/舵机** |

## 9. 扩展点

| 扩展 | 影响 |
|---|---|
| 10–16ch | 新增帧类型或 bump `PROTOCOL_VERSION`（[protocol §2.1](../../docs/protocol.md)）；通道数据结构 + 输出映射表参数化，双端同改 |
| SBUS/CRSF 输出 | 复用 UART1/2；与调试口的复用策略随输出模式配置落地 |
| 双模供电 | 硬件已设计（[pcb §3.1](../../docs/pcb.md)），固件无动作；**原型心跳 `batt_cv` 恒 0（无分压采样）**，整机板接 ADC 后填实 |
