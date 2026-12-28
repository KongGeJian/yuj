# 双板链路联调 - link-test.md

> **定位**：双板联调**操作手册**（跨模块）——怎么测、日志怎么判读；验收结论与数据记录在 [验收清单](acceptance-checklist.md)（joint）；rx 单端已通过项已清理，剩余跨端项已并入 joint 清单。
> **目标**：core 主站单向 **250Hz** 控制下发 + rx 心跳回传 + 跳频联调 + failsafe 与绑定。
> 信道/地址/帧宽见 [yj_link.h](../yuj-common/include/yj_link.h)；跳频序列见 [yj_fhss.h](../yuj-common/include/yj_fhss.h) / [protocol.md](protocol.md) §3；空口速率/周期见 protocol.md；rx 接线：[prototype-wiring.md](../yuj-rx/docs/prototype-wiring.md)。

## 1. 双板准备

| 板卡 | 烧录/供电 | 观测 |
|---|---|---|
| core 整机板 | USB 供电；`idf.py -p /dev/cu.usbmodem* flash monitor` | USB 串口 CLI（`link` / `link watch`） |
| rx Blue Pill | ST-Link：`STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.hex -rst`；**3.3V 供电** | USB-TTL（USART1，**115200 8N1**）CLI（`link` / `link watch`）；PC13 心跳、PA0 PWM |
| E01 ×2 | **仅 3.3V**，共地，天线远离金属 | — |

> 构建/烧录见 [getting-started.md](../yuj-rx/docs/getting-started.md)（cwd=yuj-rx）。

> 安全：E01 **只可 3.3V 供电**（超压即损坏），天线区保持净空、远离金属与人体；接线细节见 [prototype-wiring.md](../yuj-rx/docs/prototype-wiring.md)。

## 2. 链路参数

| 信道 | 地址 | 空口速率 | 控制帧 | 心跳帧 | 控制周期 |
|---|---|---|---|---|---|
| 跳频 2–121（120 个，见 §4） | `59 4A 6C 3E A1` | 250kbps | 19B | 5B | 4ms（250Hz） |

> 信道/地址/帧宽以 [yj_link.h](../yuj-common/include/yj_link.h)、跳频序列以 [yj_fhss.h](../yuj-common/include/yj_fhss.h) / [protocol.md](protocol.md) §3 为准。

## 3. 观测口径

两端默认不周期打印；在各自串口 CLI 输入 `link watch` 进入持续监视（立即先打一行，之后 1s 一行），按 Ctrl+X（备选 Ctrl+C）退出。单次快照输入 `link`，格式与监视行一致。

### 3.1 core（`link` / `link watch`，1s 一行）

```text
yjc link tx=<n> tx_fail=<n> up=<n> up_fail=<n> hop=<n> ch=<n> lq_up=<n> lq_down=<n> live=<0|1> bind=<0..4> round=<0..5> valid=<0|1> stored=<0|1> batt=<n>.<nn>V echo_mismatch=<n>
```

| 字段 | 正常表现 |
|---|---|
| tx | **每秒增量 ≈250**（4ms 节拍，允许少量抖动） |
| tx_fail | **0**（切信道/发射失败计数） |
| up / up_fail | 每秒增量 ≈250（收到的心跳数），与 rx 侧 `up` 增量对应；up_fail 正常恒 0 |
| hop | 每次打印增量 ≈250（计数器每帧 +1）；与 rx `hop` 相差 ≤1（见 §4） |
| ch | 当前发射信道，在 2–121 内按跳频序列变化（xorshift 序列，非顺序轮转）；两端 `ch` 均落在 2–121 跳频表（rx 收到帧后提前一跳守听，且各自 1s/2s 采样，**打印值不要求相等**）（见 §4） |
| echo_mismatch | **0**（诊断量，正常恒 0，见 §4） |
| lq_down / lq_up | ≈100（下行/上行实收率 %）；lq_down 启动后首个完整窗口前为 0 |
| live | **1**（1s 内有心跳） |
| bind | 绑定状态：0 idle / 1 running / 2 ok / 3 timeout / 4 error；稳态为 **0**（沿用 NVS）或 **2**（本次上电绑定成功） |
| round | 绑定进行中当前轮次 1–5，否则 0 |
| valid | 本次上电已应用绑定（1）；首次 NVS 无记录时为 0，需在主界面 A 页按 A（或模型设置→绑定）手动发起绑定 |
| stored | NVS 中确有绑定记录（1）；与 valid 一起看：valid=1/stored=0 表示保存失败 |
| batt | 原型 rx 无电池采样（回传 0），显示 `0.00V` 属正常 |

### 3.2 rx（`link` / `link watch`，1s 一行）

```text
yjr link rx=<n> rx_bad=<n> up=<n> up_fail=<n> hop=<n> ch=<n> lq_up=<n> live=<0|1> bind=<0..4> valid=<0|1> stored=<0|1> fs=<0|1> cfg_fail=<n>
```

| 字段 | 正常表现 |
|---|---|
| rx / rx_bad | **每秒增量 ≈250**（累计值）；rx_bad 正常恒 0 |
| hop | 每帧 +1；与 core `hop` 相差 ≤1（见 §4） |
| ch | 当前信道，在 2–121 内按跳频序列变化（xorshift 序列，非顺序轮转）（见 §4） |
| lq_up | ≈99（打印期间不轮询，非射频丢包） |
| up / up_fail | **每秒增量 ≈250**（累计值）；up_fail 正常恒 0（仅 800µs 发送超时；EN_AA=0 无 ACK 机制） |
| live | **1**（1s 内收到有效控制帧）；断链/绑定中为 0 |
| bind / valid / stored | 稳态 bind=0；已绑定时 valid=1、stored=1；本次上电绑定成功 bind=2 |
| cfg_fail | **0**（CFG/绑定保存失败计数；>0 = 预设已变但擦写失败） |
| fs | **0** 正常；**1** = failsafe 生效（≥500ms 无控制帧），恢复后回 0 |

> 另看硬件指示：PC13 正常 1s 翻转（2s 周期）、failsafe 250ms 翻转（2Hz）、绑定 125ms 翻转（4Hz）；PA0 上用逻辑分析仪测 **20ms 周期**（50Hz PWM），脉宽随 core 控制变化。

## 4. 跳频

| 项 | 内容 |
|---|---|
| 信道序列 | `yj_hop_channel(seed, hop)`，**120 信道（2–121）**，seed = `YJ_LINK_SEED_DEFAULT`（[yj_link.h](../yuj-common/include/yj_link.h)），公式见 [protocol.md](protocol.md) §3 |
| 观测 | rx `hop` 每帧 +1、`ch` 在 2–121 内按跳频序列变化（xorshift 序列，非顺序轮转）；两端 `ch` 均落在 2–121 跳频表（rx 收到帧后提前一跳守听，且各自 1s 采样，**打印值不要求相等**）；core `link` 含 `tx_fail` |
| 失步自愈 | 拔 core **≥4.5ms** 再恢复：rx 以最近一帧到达时刻为绝对锚点按 4ms 周期预测应守听 hop（从锚点直接计算，不逐拍累加，丢帧不累积误差；帧到达即重新锚定，恢复延迟 ≤1 拍+保护窗）；超过 **400ms** 无帧转全信道扫频（物理信道 2–121，每信道驻留 **1550µs**，一轮 ≈186ms）；core `echo_mismatch` 仅检出 rx 过期应答（诊断量，正常恒 0），主站是 hop 权威，不回退 |
| 已知 | 扫频非阻塞：每轮 120×**1550µs**≈**186ms**，期间主循环持续喂狗/刷状态；驻留与 4ms 节拍非整除（186/4=46.5），避免每轮同相位锁定；P5 结合 failsafe 评估 |

## 5. failsafe 与绑定

| 项 | 操作 | 预期 |
|---|---|---|
| failsafe | 断开 core ≥500ms | rx PA0=1000µs（其余 1500），PC13 250ms 翻转（2Hz，500ms 周期）；`link` 字段 `fs=1`；恢复后跟随控制帧 |
| INIT 不输出 | rx 上电但 core 未开 | PA0 无脉冲（输出门控关闭），直到收到首个有效控制帧 |
| CFG 下发 | core 链路 UP 后自动一次 | rx `link` 字段 `cfg_fail=0`；预设 = ch0 1000µs、其余 1500µs，写入 Flash（断电保持） |
| 绑定 | rx 上电 5s 内按住 PB11（PC13 4Hz；30s 无 REQUEST 自动退出）→ core 主界面 A 页按 A 发起绑定（或模型设置→绑定页 A 执行；开机不再自动绑定） | core `link` 输出 `bind=1`（进行中，最多 5 轮）→ `bind=2 valid=1 stored=1`；rx `link` 输出 `bind=1`→`bind=2 valid=1 stored=1`；双方重启后 `bind=0` 且 `valid=1 stored=1` 保持绑定 |
| 换 core 重绑 | 新 core（无绑定）+ rx 上电按 PB11 | 必须重新 REQUEST/ACCEPT；旧绑定被覆盖 |

> 绑定信道/地址见 [yj_link.h](../yuj-common/include/yj_link.h)；协议帧见 [protocol.md](protocol.md) §2。

## 6. 失败判读

| 现象 | 优先排查 |
|---|---|
| core `tx` 在涨但 `up=0` | 地址/信道两端不一致；E01 供电（**勿超 3.3V**）/未共地；天线 |
| core `tx` 正常、rx `rx=0` | core 未真正发射（CE/模式）；rx SPI 接线与供电（串口 `radio` 自检 STATUS/CONFIG/RF_CH） |
| rx `rx` 正常但 core `up=0` | 心跳未回传：rx `up=0`（TX 失败/CE 未拉高）、`up_fail>0`（800µs 发送超时；EN_AA=0 无 ACK）；或 core 收窗错位 |
| core `tx↑` 且 rx `up↑` 但 core `up≈0` | 应答时序/PRX 收尾（见 protocol §1 应答窗口） |
| rx `lq_up=0` / 波动大 | 距离/干扰/电源纹波；先靠近缩短距离复测 |
| core `live=0` | 1s 内未收到心跳（同上一条） |
| rx `ch` 不轮转，或 core `echo_mismatch>0` | 两端 seed 不一致（见 §4）；原型仅允许单主站，双主站同 seed 会互干扰 |

> 已知取舍：rx `lq_up` 为 1s 计数近似，core `live` 为简单 1s 存活判定。

> 测量数据与通过/失败结论记入验收清单（单端/联调），本文不保留记录表。
