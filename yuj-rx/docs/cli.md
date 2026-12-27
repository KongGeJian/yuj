# 串口调试 CLI - cli.md

> **定位**：yuj-rx 最小串口调试 CLI（USART1 `115200 8N1`）——接收机兜底观测/台架验证手段。
> **实现**：解析在 `App/Src/app.c`；收发在 `App/Src/cli.c`（TX 阻塞、RX 中断 + 128B 环形缓冲，逐字符回显）。
> **输入约束**：行结束符 CR 或 LF；单行 ≤63 字符；未知命令回 `unknown: ...`；不支持退格/行编辑。

## 1. 使用方式

- 通道：USART1（PA9/PA10）接 USB-TTL，`115200 8N1`；
- 发送命令后以 CR 或 LF 结束，逐字符回显，主循环解析执行；
- 上电打印 boot banner；运行中 PC13 每 1s 翻转（2s 周期；failsafe 250ms、绑定 125ms），状态行每 2s 输出一次 `rx alive ...`。

## 2. 命令一览

| 命令 | 作用 | 典型返回 |
|---|---|---|
| `stat` | 打印 uptime | `rx alive, ms=<n>` |
| `radio` | nRF24 自检（链路初始化后的实时状态） | `nRF24 STATUS=0x0E CONFIG=0x0F RF_CH=0x2D` |
| `pwm <1-8> <us>` | 单路脉宽，1000–2000µs 钳位 | `pwm ch5 = 1200 us` |
| `pwm all <us>` | 8 路统一设置 | `pwm all 1500 us` |
| `pwmstat` | 读回 TIM2/TIM4 定时器与门控状态 | 见 §3.4 |
| `pwm gate on\|off` | **台架专用**：强制开/关输出门控 | `pwm gate on (bench only; INIT/链路放行会覆盖)` |

## 3. 命令详解

### 3.1 `stat`

打印 uptime：`rx alive, ms=<n>`。

### 3.2 `radio`

nRF24 自检并打印链路初始化后的当前状态：

- `STATUS=0x0E`（无挂起标志、RX FIFO 空）；
- `CONFIG=0x0F`（PWR_UP + CRC 2B + PRIM_RX）；
- `RF_CH` 在 2–121（当前扫频/跳频信道，非复位默认）。

### 3.3 `pwm`

- `pwm <1-8> <us>`：设置单路脉宽，1000–2000µs 钳位；通道非法打印 `usage: pwm <1-8> <1000-2000>`；
- `pwm all <us>`：8 路统一设置。

实际输出受输出门控约束（INIT 关闭、收到首个有效控制帧后放行）。

### 3.4 `pwmstat`

读回 TIM2/TIM4 的 PSC/ARR/CCMR/CCER/CCR 与门控状态：

```text
TIM2 PSC=71 ARR=19999 CCMR1=0x6868 CCMR2=0x6868 CCER=0x0000 CCR=1500/1500/1500/1500
TIM4 PSC=71 ARR=19999 CCMR1=0x6868 CCMR2=0x6868 CCER=0x0000 CCR=1500/1500/1500/1500
pwm gate: off (CCER 输出门控)
```

| 字段 | 含义 |
|---|---|
| PSC/ARR | 72MHz/72=1MHz，20000 计数 = **50Hz** |
| CCMR | PWM1 + 预装载（0x6868 形态） |
| CCER | `0x0000`=INIT 不输出；`0x1111`=8 路已放行 |
| CCR | 各通道脉宽（µs），默认 1500 |

### 3.5 `pwm gate`

- `pwm gate on`：强制开启 8 路输出门控，仅用于**无 core 时台架验证波形**；
- `pwm gate off`：恢复 INIT（不输出）。

## 4. 门控语义与安全约束

- 上电 **INIT：CCER=0**，定时器在跑、CCR 有值，但引脚不输出；收到**首个有效控制帧**后自动放行（之后 failsafe 只改 CCR）；
- 台架验证：`pwm gate on` → 8 路 20ms/50Hz；`pwm all 1000/1500/2000` → 1/1.5/2ms；`pwm 5 1200` → PB6 1.2ms；测完请 `pwm gate off` 恢复 INIT；
- **勿接电调/舵机**做门控测试；
- 相关：上电/绑定/failsafe 行为见 [system-design.md](system-design.md)；双板联调步骤与日志字段见 [link-test.md](../../docs/link-test.md)。
