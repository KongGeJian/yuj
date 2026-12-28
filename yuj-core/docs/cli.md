# 串口调试 CLI - cli.md

> **定位**：最小兜底观测/排查手段——LCD 能点亮时优先用「系统设置 → 设备检测&校准」；仅当启动异常或屏幕无法点亮时，用串口 CLI 确认启动链与点屏能力。
> **实现**：在 `main/cli.h`、`main/cli.c`。
> **与 DEBUG 页分工**：CLI 是连接主机后的按需命令查询；DEBUG 页是设备端 ESP_LOG 滚动窗口（默认关闭），适合无 PC 现场排障。
> **日志策略**：启动不刷周期性遥测，只保留启动链、错误与状态变化日志；实时值改由 CLI / UI 按需查看。

## 1. 使用方式

> **通道**：原生 USB Serial/JTAG（`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`），与日志同一串口。

- 打开：`idf.py -p /dev/cu.usbmodem* monitor`；
- 出现 `yjc> ` 提示符后直接输入命令回车，`Ctrl+]` 退出；
- 类终端交互：输入逐字符回显，支持退格；CR/LF 回车执行（CRLF 只处理一次），命令输出结束后空一行再显示 `yjc> `；`link watch` 监视期间隐藏提示符、忽略其他输入，按 Ctrl+X（0x18，备选 Ctrl+C）停止并空一行回到 `yjc> `。

## 2. 命令一览

| 命令 | 作用 |
|---|---|
| `help` | 显示命令列表 |
| `status` | 启动/运行摘要 |
| `reboot` | 软件复位 |
| `link` | 链路快照与周期打印 |
| `i2c` | I2C 地址 ACK 探测 |
| `disp` | 屏显相关命令 |
| `input` | 输入快照 |

## 3. 命令详解

### 3.1 `help`

打印命令列表及简短用法。

### 3.2 `status`

打印启动摘要：固件版本、构建时间、IDF 版本、芯片信息、运行时间、输入健康、UI 状态、链路摘要。

### 3.3 `reboot`

立即软件复位；不等同于恢复出厂（清除配置请用 系统设置 → 恢复出厂）。

### 3.4 `link`

#### `link`

打印一次链路快照（单行）：
```text
yjc link tx=<n> tx_fail=<n> up=<n> up_fail=<n> hop=<n> ch=<n> lq_up=<n> lq_down=<n> live=<0|1> bind=<0..4> round=<0..5> valid=<0|1> stored=<0|1> batt=<n>.<nn>V echo_mismatch=<n>
```

#### `link watch`

进入持续监视：立即打印一行，之后每秒一行，格式同 `link`；监视期间隐藏提示符、忽略其他输入，按 **Ctrl+X**（0x18，备选 Ctrl+C）停止并空一行回到 `yjc> `。

字段说明（对应 `yjc_link_status_t`）：

通用字段（与 yuj-rx 同名同义）：

| 字段 | 含义 |
|---|---|
| `tx` / `tx_fail` | 控制帧发送数（含 CFG）/ 发送失败数（主站方向；从站为 `rx`） |
| `up` | 心跳帧计数：core 收到的有效心跳数（rx 侧为发出数） |
| `up_fail` | 心跳异常计数：core 收到但解码失败的心跳数（rx 侧为发送失败数） |
| `hop` / `ch` | 本端跳频 hop（发送序列）/ 当前 nRF24 信道（2–121） |
| `lq_up` | 上行 LQ（core→rx 控制方向，%；取 rx 心跳上报，1s 窗口） |
| `live` | 本端链路在线：1s 内收到有效心跳 |
| `bind` | 绑定状态：0 idle / 1 running / 2 ok / 3 timeout / 4 error（与 rx 同枚举） |
| `valid` / `stored` | 本次上电已应用绑定 / NVS 已持久化绑定 |

core 专有字段：

| 字段 | 含义 |
|---|---|
| `lq_down` | 下行 LQ（rx→core 心跳回传实收率，%，1s 窗口） |
| `round` | 绑定进行中当前轮次 1–5，否则 0 |
| `batt` | 接收机回传电压（V，0.01V 精度；原型 rx 无分压恒 0.00V） |
| `echo_mismatch` | 诊断量：rx 回传 hop 与当前不符次数（正常恒 0） |

### 3.5 `i2c`

I2C 地址 ACK 探测（只读）：

- I2C0：`0x48` ADS7828 / `0x68` MPU6050；
- I2C1：`0x20` TCA9555 #1 / `0x21` TCA9555 #2。

### 3.6 `disp`

- `disp fill <rrggbb>`：整屏填充指定颜色；
- `disp bars`：8 色竖条；
- `disp bl on|off`：背光开关（走 TCA9555 #2 P1_0，可确认背光通路）。

`disp fill/bars` 绕过 LVGL 直接调用显示 HAL，**仅 UI/LVGL 未启动时可用**；若 `yjc_ui_init()` 成功，CLI 标记 UI ready 并拒绝该命令，请改用设备检测页的显示屏测试。

### 3.7 `input`

打印输入快照：轴/旋钮/拨杆/按键位图（归一化值）。

## 4. 安全约束

- `disp fill/bars` 与 UI 互斥：只在 UI 未接管面板时允许，避免与 LVGL 抢面板；
- CLI 与 UI/服务并发访问外设时复用现有 HAL 驱动锁；
- `i2c`、`input` 为只读探测，不修改业务配置；
- `link` / `link watch` 只读快照，不改变链路/绑定状态。
