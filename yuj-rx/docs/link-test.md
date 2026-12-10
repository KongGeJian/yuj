# 双板链路联调 - link-test.md

> **目标（P3 验收）**：core 主站单向 **250Hz** 控制下发 + rx 心跳回传稳定。
> 信道/地址/帧宽见 [yj_link.h](../../yuj-common/include/yj_link.h)；空口速率/周期见 [protocol.md](../../docs/protocol.md)；rx 接线：[prototype-wiring.md](prototype-wiring.md)。

## 1. 双板准备

| 板卡 | 烧录/供电 | 观测 |
|---|---|---|
| core 整机板 | USB 供电；`idf.py -p /dev/cu.usbmodem* flash monitor` | USB 串口日志，每秒一行 `yjc` link 状态 |
| rx Blue Pill | ST-Link：`st-flash write build/yuj-rx.bin 0x08000000`；**3.3V 供电** | USB-TTL（USART1，**115200 8N1**）打印；PC13 心跳、PA0 PWM |
| E01 ×2 | **仅 3.3V**，共地，天线远离金属 | — |

> 构建/烧录见 [getting-started.md](getting-started.md)（cwd=yuj-rx）。

> 安全：E01 **只可 3.3V 供电**（超压即损坏），天线区保持净空、远离金属与人体；接线细节见 [prototype-wiring.md](prototype-wiring.md)。

## 2. 链路参数

| 信道 | 地址 | 空口速率 | 控制帧 | 心跳帧 | 控制周期 |
|---|---|---|---|---|---|
| 76（2.476GHz） | `59 4A 6C 3E A1` | 250kbps | 19B | 5B | 4ms（250Hz） |

> 上表抄自 [yj_link.h](../../yuj-common/include/yj_link.h)，改动以头文件为准。

## 3. 观测口径

### 3.1 core（每秒一行）

```text
link tx=<n> rx=<n> hop=<n> lq_down=<n> lq_up=<n> batt=<n>.<nn>V link=<0|1>
```

| 字段 | 正常表现 |
|---|---|
| tx | **每秒增量 ≈250**（4ms 节拍，允许少量抖动） |
| rx | 每秒增量 ≈250（心跳实收数），与 rx 侧 hb_tx 增量对应 |
| lq_down / lq_up | ≈100（下行/上行实收率 %）；lq_down 启动后首个完整窗口前为 0 |
| link | **1**（1s 内有心跳） |
| batt | 原型 rx 无电池采样（回传 0），显示 `0.00V` 属正常 |

### 3.2 rx（每 2s 一行）

```text
rx alive <ms> ms, frames=<n> bad=<n> hop=<n> lq_up=<n>% hb_tx=<n> hb_fail=<n>
```

| 字段 | 正常表现 |
|---|---|
| frames | **每秒增量 ≈250**（累计值） |
| bad | 0（累计值） |
| hop | 与 core `hop` 相差 ≤1（原型不切信道，hop 仍每帧递增，两端允许相差 1） |
| lq_up | ≈99（打印期间不轮询，非射频丢包） |
| hb_tx | **每秒增量 ≈250**（累计值）；hb_fail 0 |

> 另看硬件指示：**PC13 1Hz 翻转**；PA0 上用逻辑分析仪测 **20ms 周期**（50Hz PWM），脉宽随 core 控制变化。

## 4. 失败判读

| 现象 | 优先排查 |
|---|---|
| core `tx` 在涨但 `rx=0` | 地址/信道两端不一致；E01 供电（**勿超 3.3V**）/未共地；天线 |
| core `tx` 正常、rx `frames=0` | core 未真正发射（CE/模式）；rx SPI 接线与供电（串口 `radio` 自检 STATUS/CONFIG/RF_CH） |
| rx `frames` 正常但 core `rx=0` | 心跳未回传：rx `hb_tx=0`（TX 失败/CE 未拉高）、`hb_fail>0`（800µs 超时/ACK 异常）；或 core 收窗错位 |
| core `tx↑` 且 rx `hb_tx↑` 但 core `rx≈0` | 应答时序/PRX 收尾（见 protocol §1 应答窗口） |
| rx `lq_up=0` / 波动大 | 距离/干扰/电源纹波；先靠近缩短距离复测 |
| core `link=0` | 1s 内未收到心跳（同上一条） |

> 已知取舍：rx `lq_up` 为 1s 计数近似，core `up` 为简单存活判定，P4 完善滑窗与 failsafe。

## 5. 实测记录

| 时间 | 距离 (m) | lq down % | lq up % | tx 1s 增量 | rx 1s 增量 | 备注 |
|---|---|---|---|---|---|---|
|  |  |  |  |  |  |  |
|  |  |  |  |  |  |  |
|  |  |  |  |  |  |  |
