# 串口调试 CLI - cli.md

> **定位**：yuj-rx 最小串口调试 CLI（USART1 `115200 8N1`）——接收机兜底观测/台架验证手段。
> **实现**：终端交互/命令分发/周期打印在 `App/Src/cli.c`；串口收发（TX 阻塞、RX 中断 + 128B 环形缓冲）与日志输出（`LOGI`）在 `App/Src/log.c`。
> **输入约束**：类终端交互，空闲显示 `yjr> `；行结束符 CR 或 LF（CRLF 只处理一次）；单行 ≤63 字符；支持退格（0x7F/0x08），忽略其他控制字符；未知命令回 `unknown: ...`；`link watch` 监视期间忽略其他输入，仅响应 Ctrl+X（0x18，备选 Ctrl+C）。
> **输出约束**：启动只打印一次 boot banner；不做默认周期打印，观测项通过 `status` / `link` 命令按需获取；命令输出后空一行再显示 `yjr> `（`link watch` 监视期间连续输出无空行、不显示提示符，Ctrl+X 退出后空一行回到提示符）。

## 1. 使用方式

- 通道：USART1（PA9/PA10）接 USB-TTL，`115200 8N1`；
- 发送命令后以 CR 或 LF 结束（终端需启用行结束符；发送消息模式若无附加换行，命令只会回显不执行）；
- 输入逐字符回显（`yjr> help`），回车换行执行命令，输出结束后空一行重新显示 `yjr> `；
- `link watch` 进入持续监视，按 **Ctrl+X**（0x18，备选 Ctrl+C）退出并回到提示符。

## 2. 命令一览

| 命令 | 作用 |
|---|---|
| `help` | 显示命令列表 |
| `status` | 启动/运行摘要 |
| `reboot` | 软件复位 |
| `link` | 链路快照与周期打印 |
| `radio` | nRF24 自检 |
| `pwm` | PWM 输出设置/状态/台架门控 |

## 3. 命令详解

### 3.1 `help`

打印命令列表及简短用法。

### 3.2 `status`

打印运行摘要：构建时间、运行时间（uptime）、配置来源（flash/defaults）、failsafe 超时、当前链路摘要。示例：

```text
yuj-rx status build=<date time> uptime=<n> ms cfg=<flash|defaults> failsafe=<ms> link=<0|1> bind=<0|1> fs=<0|1>
```

### 3.3 `reboot`

软件复位（`NVIC_SystemReset`，NVS/flash 配置不受影响）。

### 3.4 `link`

#### `link`

打印一次链路快照（单行）

```text
yjr link frames=<n> bad=<n> hop=<n> ch=<n> lq_up=<n> hb_tx=<n> hb_fail=<n> cfg_fail=<n> fs=<0|1> bind=<0|1>
```

#### `link watch`

进入持续监视：立即打印一行，之后每秒一行，格式同 `link`；监视期间隐藏提示符、忽略其他输入，按 **Ctrl+X**（0x18，备选 Ctrl+C）停止并空一行回到 `yjr> `。

| 字段 | 含义 |
|---|---|
| `frames` / `bad` | 已收有效控制帧数 / 坏帧数 |
| `hop` / `ch` | 当前 hop / 当前信道（2–121） |
| `lq_up` | 上行 LQ（%，1s 窗口） |
| `hb_tx` / `hb_fail` | 已发心跳帧数 / 发送失败数 |
| `cfg_fail` | CFG/绑定写 Flash 失败计数（正常 0） |
| `fs` | failsafe 生效中（1） |
| `bind` | 绑定模式中（1） |

### 3.5 `radio`

nRF24 自检并打印链路初始化后的当前状态：

- `STATUS=0x0E`（无挂起标志、RX FIFO 空）；
- `CONFIG=0x0F`（PWR_UP + CRC 2B + PRIM_RX）；
- `RF_CH` 在 2–121（当前扫频/跳频信道，非复位默认）。

### 3.6 `pwm`

#### `pwm`

`pwm`：读回 TIM2/TIM4 的 PSC/ARR/CCMR/CCER/CCR 与门控状态：

```text
TIM2 PSC=71 ARR=19999 CCMR1=0x6868 CCMR2=0x6868 CCER=0x0000 CCR=1500/1500/1500/1500
TIM4 PSC=71 ARR=19999 CCMR1=0x6868 CCMR2=0x6868 CCER=0x0000 CCR=1500/1500/1500/1500
pwm gate: off (CCER output gate)
```

| 字段 | 含义 |
|---|---|
| PSC/ARR | 72MHz/72=1MHz，20000 计数 = **50Hz** |
| CCMR | PWM1 + 预装载（0x6868 形态） |
| CCER | `0x0000`=INIT 不输出；`0x1111`=8 路已放行 |
| CCR | 各通道脉宽（µs），默认 1500 |

#### `pwm ch`
- `pwm ch <1-8> <us>`：设置单路脉宽，1000–2000µs 钳位；通道非法打印 `usage: pwm ch <1-8> <1000-2000>`；
- `pwm ch all <us>`：8 路统一设置；

> 实际输出受输出门控约束（INIT 关闭、收到首个有效控制帧后放行）。

#### `pwm gate <on|off>`

- `pwm gate on`：强制开启 8 路输出门控，仅用于**无 core 时台架验证波形**；
- `pwm gate off`：恢复 INIT（不输出）。

## 4. 门控语义与安全约束

- 上电 **INIT：CCER=0**，定时器在跑、CCR 有值，但引脚不输出；收到**首个有效控制帧**后自动放行（之后 failsafe 只改 CCR）；
- 台架验证：`pwm gate on` → 8 路 20ms/50Hz；`pwm ch all 1000` / `1500` / `2000` 分别测 1/1.5/2ms；`pwm ch 5 1200` → PB6 1.2ms；测完请 `pwm gate off` 恢复 INIT；
- **勿接电调/舵机**做门控测试；
- `link` / `link watch` 只读统计，不改变链路/绑定状态；
- 相关：上电/绑定/failsafe 行为见 [system-design.md](system-design.md)；双板联调步骤与日志字段见 [link-test.md](../../docs/link-test.md)。
