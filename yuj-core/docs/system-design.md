# 软件系统详设 - system-design.md

> **Scope**：模块架构级详设——运行时任务/消息机制、各服务模块职责与状态机、UI 架构与屏树、失败处理、测试接缝。
> **约束**：需求以 [PRD-stage-1.md](../../docs/prd/PRD-stage-1.md) 为准；总架构/菜单树/按键交互见 [architecture.md](../../docs/architecture.md) §4；组件边界与依赖以 [project-skeleton.md](project-skeleton.md) §2 为单一真源；协议契约见 [protocol.md](../../docs/protocol.md)；引脚与充电电路以原理图（`hw/yuj-core`）为准，软件只依赖本文列出的能力。
> **惯例**：能从代码推导的实现细节不写；状态机/时序/屏树用图，参数与口径用表。

## 1. 运行时骨架（FreeRTOS）

### 1.1 启动顺序

```text
NVS → board → hal_display → lvgl_port → hal_input / hal_io
→ svc_storage → svc_model（载入当前模型）→ svc_input → svc_power → svc_link → svc_feedback
→ app_ui（建屏）→ 启动 power / feedback / ui / input 任务 → link_task 就绪后加入（等 input 通知）
```

- HAL 初始化失败：**除射频外降级继续**，UI 系统信息页红标；射频失败 → **不启动 link_task**，输入/UI/菜单/校准不受影响，主界面持续告警。

### 1.2 任务划分

| 任务 | 优先级 | 核 | 栈 | 触发 | 职责 | 数据位置 |
|---|---|---|---|---|---|---|
| `link_task` | 21（最高） | 1 | 6 KB | **等 input 通知（1.2ms 超时）** | 取最新快照 → 组帧/切信道/TX → 收遥测 → LQ → 发布快照 | 内部 RAM，热路径 `IRAM_ATTR` |
| `input_task` | 20 | 1 | 4 KB | **自持 4ms `vTaskDelayUntil`** | ADS7828 8ch + TCA×2 + 直连键 → 去抖/解码/映射 → 快照 + 按键事件 → 通知 link | 内部 RAM |
| 事件循环（**IDF 默认 loop**） | 20 | 0 | 默认 ≈2.8 KB | esp_event | 分发状态类事件，**只投递不干活**（不写 NVS、不调 `lv_*`） | — |
| `ui_task`（esp_lvgl_port） | 5 | 0 | 8 KB | LVGL | 唯一可调 `lv_*` 的上下文；**模型唯一写入者**（含防抖落盘） | 绘制缓冲 PSRAM |
| `power_task` | 4 | 0 | 3 KB | 50ms | 充电位 20Hz + 电池 ADC 10Hz → 状态机 → 事件 | 内部 RAM |
| `feedback_task` | 3（最低） | 0 | 4 KB | 队列 | 震动 PWM 模式 + I2S 音调（阻塞播放不占 UI） | 内部 RAM |
| 阶段二三：WiFi/BLE/音频流 | 最低 | **0** | — | — | 固定 core 0，不干扰链路；链路独占 core 1 | — |

- 优先级数值在 `sdkconfig.defaults` 固化；**link 不得高于 esp_timer/WiFi 任务**（否则被系统任务抢占造成节拍抖动）。
- **事件循环用 IDF 默认 loop**（`esp_event_loop_create_default`：core 0、优先级 20、队列 32）：与 core 1 的 link/input **跨核**，同优先级不互相抢占，**无需自建 loop**；仅当需要更大队列/栈时再改 `esp_event_loop_create`。
- 链路+输入绑 core 1、其余绑 core 0：与阶段三 WiFi/BLE 天然隔离。

### 1.3 4ms 窗口时序（input 持节拍、link 等新样本）

```text
t=0.00  input: vTaskDelayUntil 到期 → ADS 8ch ≈0.8ms + TCA×2 ≈0.15ms + 解码/映射 ≈0.2ms
t=1.15  input: 原子换页快照（seq++）→ 通知 link
t=1.15  link: 被通知唤醒（1.2ms 超时）→ 组帧 0.05ms → 切信道 130µs → TX ≈0.8ms → 切 RX 等遥测 ≈1.2ms
t=3.30  link: 解遥测 / hop_count 校验 / LQ 窗口更新 → 发布快照
t=4.00  下一拍（余量 ≈0.7ms）
```

- **超时降级**：link 等通知 1.2ms 未到 → 本拍用上一快照发帧并置 `INPUT_STALE`（不阻塞链路）；**连续 3 拍** → 告警事件。
- **input 自持节拍**：按键/UI 不依赖 link 是否存在（射频故障不启动 link 也不影响输入）；link 就绪后按 input 的节拍取新样本（以 `seq` 判新旧），无 link 时通知自然无消费者。
- **同核优先级**：input 20 < link 21，link 处理期间会压住下一拍采样——这是 4ms 预算内的设计（链路 ≈2.15ms、余量 ≈0.7ms），不是缺陷。

### 1.4 消息机制

| 通道 | 承载 | 实现 |
|---|---|---|
| **快照**（高频、只要最新值） | 通道值、链路状态+LQ+遥测、电量/充电态 | 双缓冲 + C11 `atomic` 换页索引；输入每拍 `seq++`，读者零锁拷贝，实时路径不分配 |
| **事件**（低频、需即时） | 充电态变化、低电/严重低电、LINK_DOWN/UP、按键 DOWN/LONG/UP、模型切换、绑定结果 | `esp_event` 默认循环，每类一个 event base；payload 定长 |
| **队列** | 反馈动作（震动/音调） | feedback 专用队列 |
| **禁止** | 实时任务内打印 / 阻塞 I2C 重试 / 写 NVS / `lv_*` | 违者走 PR 拒收 |

### 1.5 内存与中断

| 项 | 决定 |
|---|---|
| LVGL 绘制 | **PSRAM 整屏双缓冲 2×153.6KB**（32B 对齐，`MALLOC_CAP_SPIRAM`）+ TE 同步；实测帧率不足则退内部 RAM 分块 |
| 实时数据/栈 | 全部内部 RAM；链路/输入热路径不得触碰 PSRAM |
| nRF24 IRQ | ISR 只置标志/写环形缓冲；SPI 事务只在 `link_task` 内发起 |
| 落盘 | 仅 `ui_task` 写 NVS，模型改动 500ms 防抖；链路只读快照 |
| Watchdog | 链路任务 `vTaskDelayUntil` 主动让出，无需喂狗；`ui_task` 挂 esp_task_wdt（卡死复位，coredump 留存） |

## 2. 服务模块

### 2.1 `svc_input` — 输入流水线

```text
raw(4ms) → 去抖(2–3 次确认) → 拨杆解码 → 校准(零点/行程) → 通道映射(反向/微调/行程/EXPO)
        → 12ch 快照（int16，-1000..+1000） + 按键事件（DOWN / LONG≥600ms / UP，UP 带 held_ms）
```

| 子职责 | 口径 |
|---|---|
| 采样 | ADS7828 CH0–3 摇杆、CH4–5 旋钮（CH6–7 预留）；TCA1 P0 = 方向+XYAB 8 键、P1_0–3 = 肩键 4 键（P1_4–7 扩展）；TCA2 P0 = 4 拨杆 ×2 位（**2-3-3-2 布局，按 3 档编码**，2 档杆第二输入按实物决定） |
| 去抖 | 轮询组连续 2–3 次一致才生效（8–12ms）；View/Menu 直连键时间戳滤波（pcb.md §2.1 定稿） |
| 拨杆 | 2 位编码 → 位置 `{-1,0,+1}`；**解码表是配置而非硬编码**（2 档换 3 档零改版） |
| 零点 | 上电 `ZERO_CAPTURE` 2s 静止均值定零（UI 提示「手离杆」）；运行中一阶低通慢跟踪缓漂 |
| 映射 | 每通道：源 → 反向 → 微调 → 行程(min/max) → EXPO；参数来自当前模型只读快照 |
| 按键事件 | 只发 DOWN/LONG/UP；**SHORT = UP 且 held_ms<600**；**重复加速由 UI 实现**（输入不做导航语义） |
| 失败 | I2C 读失败 → 沿用上次快照 + 计数；连续 ≥3 拍 → `INPUT_FAULT`，不阻塞链路 |

**对外契约（统一输入模型）**——一份快照 + 一个事件基，14 键 / 4 拨杆 / 6 轴共用：

| 接口面 | 内容 |
|---|---|
| 快照 | `keys[]`（down / long_fired / held_ms）、`switches[]`（-1/0/+1）、`axes[]`（-1000..+1000）、`seq` / `ts_ms` |
| 事件 | 按键 `DOWN` / `LONG` / `UP`；拨杆变更（可选） |
| 查询 | 按 ID 取单键状态 / 取全量快照；**input 是唯一写者**，消费方只读 |

- 电平/连续值走快照（多消费者各自下拉）；边沿走事件（一次发布、N 个订阅者）。
- 新增输入只加描述表一项，不改调用方接口。

**校准状态机**（向导由 UI 驱动，状态在 svc_input）：

```text
IDLE ──上电──▶ ZERO_CAPTURE ──2s──▶ READY
READY ──向导开始──▶ CENTER ──确认──▶ AXIS_MIN ──逐轴──▶ AXIS_MAX ──▶ SAVE ──▶ READY
                                             └─取消/超时──▶ READY（保留旧值）
```

### 2.2 `svc_link` — 链路主站

```text
INIT ──绑定表为空──▶ UNBOUND（只响应绑定命令）
  └──有绑定──▶ SEARCHING ──收到遥测──▶ UP ──1s 窗口零遥测（≈250 帧）──▶ SEARCHING
UNBOUND/UP ──UI 发起绑定──▶ BINDING（10s 超时，固定信道+地址广播）──成功──▶ UP
```

```c
/* 4ms 主循环结构（落地照此） */
for (;;) {
    vTaskDelayUntil(&next, pdMS_TO_TICKS(4));
    signal_input_tick();                    /* 唤醒 input_task */
    bool fresh = take_input_done(1200);     /* µs 超时 */
    frame = build_ctrl_frame(snapshot, model, power_flags, hop_count);
    radio_set_channel(yj_hop_channel(s_bind.seed, (uint8_t)hop_count));   /* 130µs */
    radio_tx(frame);
    radio_rx_window(TELEM_WINDOW);          /* 1.2ms，收不到不算错 */
    if (telem_valid) { parse_telem(); lq_window_update(); echo_mismatch_count(); }
    publish_link_snapshot(fresh, lq);
    hop_count++;
}
```

| 子职责 | 口径 |
|---|---|
| 组帧 | 12ch ×11bit；flags 含**低电/严重低电**（取 `svc_power` 快照）；hop_count；命令域 |
| 命令通道 | 绑定 / failsafe 下发 / 参数写入，**挂低频队列插入控制帧，不另开时隙** |
| LQ | 1s 滑动窗口 实收/应收；下行本地统计，上行取心跳回传；门限可配 |
| 失步自愈 | rx 静默 **4.5ms** 起逐拍追信道（**≤400ms**），**>400ms** 转扫频（**1550µs/信道**，非 4ms 整倍，一轮 ≈186ms），通常数秒内重同步；core `echo_mismatch` 仅检出 rx 过期应答（正常恒 0），主站是 hop 权威，不回退 |
| 事件 | `LINK_UP` / `LINK_DOWN`（状态沿触发一次）/ `LQ_LOW` / `BIND_OK` / `BIND_TIMEOUT` |
| 边界 | **failsafe 由接收机执行**；本端只下发配置 + 本端告警，不做输出接管 |

> 实现备注（P3/P4）：链路任务内用 `input_read_all_fast` 直读 ADS7828（1ms/事务、静默）；`svc_input` 迁移见 [todo.md](../../docs/todo.md) §1.3。

> 实现备注（P5）：CFG 占用一个 hop 槽并前移 hop；rx 靠 4.5ms 追帧桥接被 CFG 占用的 hop（rx 不得在 handle_cfg 刷新 µs 追帧时间戳）；failsafe 预设只在链路 up 边沿下发一次。

### 2.3 `svc_power` — 电源与充电

**软件可见的硬件能力**（细节见原理图，软件只依赖此表）：

| 信号 | 接口 | 有效电平 | 软件语义 |
|---|---|---|---|
| `TP5100_CHRG` | TCA2 P1_1 | 低 | 快充路径正在充电 |
| `IP2326_LED_SENSE` | TCA2 P1_2 | 低 | 慢充中；高 = 灭/充满；翻转 = 故障 |
| `CH224_PG` | TCA2 P1_3 | 低 | PD 协商成功（辅助，不单独判快充） |
| `TP5100_STDBY` | TCA2 P1_4（可选） | 低 | 快充充满；与 CHRG 都高 = 故障/无电池 |
| `BAT_ADC` | S3 GPIO1 / ADC1_CH0 | 模拟 | 电池电压；68K/15K 分压 |

```text
CHARGE_NONE ──插 5V──▶ CHARGE_SLOW ──充满──▶ CHARGE_FULL
     │                     │
     └──插 PD 9V/12V──▶ CHARGE_FAST ──充满──▶ CHARGE_FULL
                           │
                      IP LED 闪烁 / CHRG+STDBY 都高
                           ▼
                       CHARGE_FAULT
```

| 状态 | 判据 | 电池图标 |
|---|---|---|
| `CHARGE_NONE` | CHRG 高，IP LED 灭 | 无闪电 |
| `CHARGE_SLOW` | CHRG 高，IP LED 亮 | **1 个闪电** |
| `CHARGE_FAST` | CHRG 低 | **2 个闪电** |
| `CHARGE_FULL` | IP LED 灭 + 电池≈8.3–8.4V；或 STDBY 低 | 充满图标，无闪电 |
| `CHARGE_FAULT` | IP LED 翻转；或 PG 低 + CHRG/STDBY 都高 | 故障图标/告警，无闪电 |

- 优先级：`FAULT > FAST > SLOW > FULL > NONE`。
- **FAST 只看 CHRG**：快充旁路跳线短接时 PD 5V 也会拉低 PG，但 CHRG 仍高 → 1 个闪电。
- 9V/12V 时 IP2326 过压停充、IP LED 灭，只有 TP5100 CHRG 低 → 2 个闪电。

| 项 | 口径 |
|---|---|
| 采样 | 充电位 50ms、连续 3 次确认；IP LED 按 **1.5s 窗口**判闪（稳定亮/灭正常，窗口内多次翻转 = 故障） |
| 电量 | 10Hz 中值 + EMA；`Vbat = Vadc × (68+15)/15` × NVS 单点校准系数；6.0–8.4V 映射 0–100% |
| 低电 | 警告 **6.4V**、严重 **6.1V**，0.1V 回差（早于 BMS 实际过放点，FM7021DB 为 4.5V 组） |
| 充电时 | 电量做充电补偿，不把瞬时抬压当真实电量；UI 用充电动画 |
| 事件 | `CHARGE_STATE_CHANGED`、`BATTERY_LEVEL`（整百分比变化才发）、`BATTERY_LOW`、`BATTERY_CRITICAL` |
| 快照 | 充电态、mV、百分比、flags（链路组帧 / UI 共用） |
| 失败 | I2C 读失败保持上一充电态，不误报 FAULT |

**首件验证**（结果回写本表；条目生命周期见 [todo.md](../../docs/todo.md) §1.4）：

| 场景 | 期望 |
|---|---|
| 5V 普通充电器 | 1 个闪电；IP LED 亮 |
| PD 9V/12V 快充 | 2 个闪电；CHRG 低 |
| PD 5V（旁路跳线短接） | 1 个闪电（CHRG 高、IP LED 亮） |
| 充满 / 拔线 | 无闪电；充满时 IP LED 灭（STDBY 低若接） |
| IP2326 异常 | IP LED 闪烁 → 故障图标 |
| ADC 校准 | 6.0/7.2/8.4V 三点误差 ≤±0.1V |

### 2.4 `svc_model` + `svc_storage` — 模型与持久化

| 层 | 内容 |
|---|---|
| 模板 | 车型 → 默认通道映射/失控值（越野车/货车/无人机/轮船/坦克/自定义） |
| 实例 | 编号自动分配、可命名；**通道设置/失控保护/输出模式随模型**；全局校准/显示设置不随模型 |
| 绑定表 | 模型 ↔ 接收机（地址+跳频种子），一控多机，切模型自动对端 |
| RAM 快照 | 当前模型整包只读快照，`svc_input`/`svc_link` 读；**唯一写入者是 ui_task** |
| NVS | 命名空间 `cfg`（全局设置/校准/绑定表）、`model`（实例）、`meta`（schema 版本）；禁止魔法字符串散落（core law §5） |
| schema | `meta.version` + 迁移链 `vN→vN+1`；**升级必须保留已建模型**（硬性要求） |
| 写入 | 改动 500ms 防抖落盘，UI 显示「保存中」；恢复出厂 = 清模型/绑定，校准可选保留 |

### 2.5 `svc_feedback` — 震动 + 音频

| 事件 | 震动 | 音频 |
|---|---|---|
| `MENU_MOVE` / `CONFIRM` / `BACK` | 短脉冲 10ms | 短提示音 |
| `LOW_BATTERY` / `CRITICAL` | 双脉冲 / 三脉冲 | 低音提示 |
| `LINK_DOWN` | 长震 300ms | 降调 |
| `MODEL_SWITCH` / `BIND_OK` | 中脉冲 | 上行双音 |
| `CHARGE_FAULT` | 双脉冲 | 告警音 |

- 表驱动：id → {震动段序列, 音调序列}，不散落调度代码；**100ms 内同 id 去重**；全局静音只关震动。
- 音调走 `feedback_task` 阻塞播放（16kHz 正弦），不占 UI；WAV 音效归阶段二。

## 3. UI 设计（LVGL）

### 3.1 视觉与组件规范

> 定稿原型：`ui-wireframes.drawio` 第 16 帧「组件与状态」。

| 项 | 规定 |
|---|---|
| 主题 | 全局暗色（定稿）；系统设置「主题」阶段一不启用，仅预留 |
| 色板 | 底 `#0F172A`；卡片/行 `#1E293B`；描边/轨道 `#334155`；选中底 `#1E3A8A`；主文字 `#F8FAFC`；次文字 `#94A3B8`；强调/选中 `#3B82F6`；一级未选指示 `#8B5CF6`；在线 `#22C55E`；低电/故障 `#EF4444`；状态栏底黑 |
| 圆角 | 统一 macOS 圆角：机身/浮层 12，卡片/行 8–12，应用图标块 22%（渐变底 + 白色图形），指示器胶囊 50% |
| 字体 | 状态栏/正文/标题三级（线框字号为示意，实现字号与裁剪见 3.2） |
| 状态栏 | 高 20：**左**信号格 + `LQ ↓x ↑y`；**中** A/B、`n/5`、二级页名；**右**电池 |
| 电池 | 横放描边电池（26×13 + 正极帽），居中叠加百分比；文字颜色随填充自适应（≥70% 黑、≤30% 白、中间描边）；**<20% 红框**；充电时数字换闪电：**1 折=慢充、2 折=快充**；故障红框「!」 |
| 一级指示器 | 5 个大圆角胶囊（8×5，当前 20×5 蓝色） |
| 二级指示器 | 小圆点，当前页蓝色 |
| 底部提示浮层 | 高 20 半透明黑条，列本页可用键；显示 5s 自动隐藏；「新手友好」开启时常驻 |
| NavBar | 高 24 深色标题居中，一级/二级统一 |

### 3.2 实现骨架

| 项 | 决定 |
|---|---|
| LVGL 接入 | `esp_lvgl_port` 2.9.0（task + `lv_lock` + tick）；编不过退化为自写 ~30 行适配 |
| 屏幕模型 | **一次只存在一个屏**：push 建、pop 删；导航栈深 ≤3，常驻数据在服务层而非屏对象 |
| 导航 | 栈式 push/pop；**View 长按 = 清栈回主界面**；**主界面 View 短按 = A/B 切换**（架构 §4.1/§4.3） |
| 输入 | `svc_input` 按键事件 → 事件循环 → **`lv_async_call` 入 UI 任务**；焦点用 LVGL group |
| 长按加速 | UI 收 `LONG` 后自持定时器：600ms 起 ±1，2s 后切 ±10（导航语义在 UI） |
| 字体 | 中文按用字裁剪 → assets 分区（9MB），运行期 `lv_font_load`；字号 14/20/28 |
| 防撕裂 | TE（GPIO8）作 vsync 源 + PSRAM 整屏双缓冲 |
| 背光 | **纯开关无调光**（TCA2 P1_0）：显示设置只做**开/超时/主题**，**不做亮度**（硬件约束） |

### 3.3 屏树（阶段一可见部分；阶段二/三入口隐藏或标 demo）

```text
[主界面 A 摘要] ⇄ [主界面 B 详情]          View 短按切换
  X 键 → [快捷微调浮层]（覆盖式）
    │ Menu
    ▼
[一级：5 页轮播]  ←→ 切换  A 进入  View 返回
 ├ 模型管理 ─┬ 当前模型 / 模型列表（切换/重命名/删除）
 │           ├ 新建模型 → [模板选择：越野车/货车/无人机/轮船/坦克/自定义]
 │           └ 模型设置 ─┬ 通道设置（源/反向/行程/微调/EXPO）
 │                       ├ 失控保护（逐通道安全值 + 触发时间）
 │                       └ 输出模式（50/333Hz、SBUS 开关）
 ├ 游戏大厅（阶段二 demo）
 ├ 模拟手柄（阶段二 demo）─┬ 连接模式（USB HID / BLE HID）
 │                          ├ 按键映射
 │                          ├ PC 联机（CDC）
 │                          └ 模拟练习
 ├ 网络信息（阶段二/三 demo；天气、NTP、网页等）
 └ 系统设置 ─┬ 校准向导（摇杆/旋钮）
             ├ WiFi、蓝牙设置
             ├ 绑定向导（配对 + LQ 门限）
             ├ 显示设置（背光开关/超时/主题/默认主界面）
             ├ 新手友好（底部提示常驻）
             ├ 系统信息（版本/电量/运行时间/双向 LQ）
             ├ 恢复出厂
             └ 关于
[调试 / 异常日志]（仅故障时记录；入口在系统信息）
```

### 3.4 线框图

![UI 线框图（16 帧）](ui-wireframes.drawio.png)

- 源文件 `ui-wireframes.drawio`（单页 16 帧，240×320 比例）；改版直接编辑源文件后重新导出。

### 3.5 数据绑定与刷新

| 数据 | 通道 | 频率 |
|---|---|---|
| 状态类（低电/链路断开/充电态/模型切换） | 事件 → `lv_async_call` | 事件触发 |
| 通道条、电量百分比、双向 LQ | UI `lv_timer` 读服务快照 | 10Hz（不给 250Hz 数据发事件） |
| 菜单导航/数值编辑 | 按键事件 → 焦点/编辑态 | 事件触发 |

**状态栏常驻**（所有屏共用）：**左**信号格 + 双向 LQ；**中**主界面 A/B、一级页 `n/5`、二级页名；**右**电池（百分比叠加；<20% 红、充电 1/2 折闪电、故障「!」）；低电/链路断开转警示色并触发震动。

**底部提示浮层**：按页列出可用键（`←→`/`A`/`View`…），显示 5s 自动隐藏；「新手友好」开启时常驻。

### 3.6 按键交互落地

| 键 | UI 层动作 |
|---|---|
| Menu | 短按：进入菜单 / 确认 |
| View | 短按：返回上级；**主界面：A/B 切换**；长按：清栈回主界面 |
| 十字 ↑↓ | 列表导航 / 数值 ±1；`LONG` 后 600ms 起连续，2s 后 ±10 |
| 十字 ←→ | 一级页轮播切换 / 页签切换 / 数值快调 |
| ABXY | 菜单内 A=确认 Y=返回；主界面 X=快捷微调浮层、B=静音震动 |
| L1/R1 | 列表翻页；主界面 LQ/电压放大视图 |

## 4. 失败处理与降级

| 故障 | 行为 | 用户可见 |
|---|---|---|
| HAL 初始化失败（非射频） | 降级继续，故障项记录 | 系统信息页红标 |
| 射频初始化/自检失败 | 链路禁用，菜单与校准仍可用 | 主界面持续告警 + 震动 |
| I2C 读失败（输入） | 沿用上次快照 + 计数，连续 3 拍告警 | 状态栏输入异常标记 |
| I2C 读失败（电源） | 保持上一充电态 | 电量冻结标注 |
| 链路断开 | SEARCHING，继续发帧 | `LINK_DOWN` 状态栏 + 震动，恢复自动 |
| `input_done` 超时 | 发上一快照，置 STALE | 仅调试计数 |
| NVS 损坏/满 | 迁移失败 → 默认模型 + 备份原分区 | 提示「设置已重置」，**模型优先不丢** |
| UI 卡死 | esp_task_wdt 监控 | 复位 + coredump |
| 低电/严重低电 | 事件 → 震动 + 状态栏变色 | 6.4V / 6.1V |

## 5. 测试接缝

| 层 | 测什么 | 方式 |
|---|---|---|
| `yuj-common` | 帧编解码、跳频序列、LQ 窗口 | Host CTest，零平台依赖 |
| `svc_input` | 去抖/拨杆解码/映射/EXPO/校准 | HAL 注入 stub（喂原始码序列） |
| `svc_power` | 充电状态机（故障/优先级/回差） | 注入 TCA 位序列 + ADC 序列 |
| `svc_model` | schema 迁移、绑定表、恢复出厂 | 临时 NVS 分区 |
| `svc_link` | 组帧内容、failsafe 下发序列、失步重对齐 | 假 radio（记录发送序列） |
| `test_apps` | 上板联调（250Hz、failsafe 实测） | 独立 IDF 工程，随实机段 |

> 测试不放宽可见性（总规范 §1.4）：private 用反射/接缝，替身从 HAL 边界注入。

## 6. 扩展点（阶段二三）

| 需求 | 预留方式 |
|---|---|
| USB HID/CDC 双模式 | 阶段二独立 `svc_usb`；HID 模式复用通道快照，CDC 走 UART/H1 排针 |
| 游戏大厅 | 一游戏一 `.c` 注册到大厅列表；只读通道快照 + 屏幕栈，不侵入核心 |
| 蓝牙手柄 | BLE HID 任务绑 core 0，最低优先级 |
| 图传/GPS | 遥测帧分片轮播已在协议预留；UART1 走 H1 排针 |
| 天气/NTP | WiFi 任务 core 0；与 nRF24 控制链路无共享资源 |
