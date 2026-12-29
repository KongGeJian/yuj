# 链路协议 - protocol.md

> 两端固件共同契约。链路需求以 `./prd/` 为准。
> - 变更纪律见 [yuj-common 模块规范](../yuj-common/docs/ai-coding/law.md)

## 0. 当前版本

> 历史见 [version-log.md](../yuj-common/docs/version-log.md)

当前协议版本 `YJ_PROTOCOL_VERSION = 3` （宏定义见 `yuj_version.h`）。

## 1. 总体：主从 TDMA ping-pong

**遥控端 = 主站**（掌控节拍），**接收机 = 从站**（被点名后固定窗口应答）；无冲突、无 CSMA。

| 参数 | 取值 |
|---|---|
| 控制周期 | **4ms（250Hz）** |
| 空口速率 | **250kbps** |
| 可靠性 | nRF24 硬件 CRC + 应用层心跳应答 |

### 1.1 整体流程

```mermaid
flowchart TD
    BOOT["上电或复位"] --> KEY{"RX 上电 5s 内按 PB11?"}
    KEY -->|是| BIND["BIND 绑定握手 §1.4"]
    KEY -->|否| LINK["建链与同步 §1.5"]
    BIND -->|成功或超时结束| LINK
    LINK -->|首次同步成功| BEAT["正常拍循环 §1.2"]
    BEAT -->|链路 up 边沿或换模型| CFG["CFG 下发 §1.3"]
    CFG --> BEAT
    BEAT -->|漏帧| RESYNC["预测追帧或全信道扫频 §1.5"]
    RESYNC -->|收到 CTRL| BEAT
    BEAT -->|断链 500ms 以上| FS["RX failsafe 输出预设 §5"]
    FS -->|恢复有效 CTRL| BEAT
```

### 1.2 正常拍：CTRL + 心跳

```mermaid
sequenceDiagram
    autonumber
    participant C as 遥控端(主站)
    participant R as 接收机(从站)
    Note over C,R: 每 4ms 一拍，hop=n，信道 ch(seed,n)
    C->>C: 切信道 ch(n)
    Note over C,R: TX 模式 　　　　　　　　　　　　　　　　 RX 模式
    C->>R: CTRL 19B（hop + 12ch）
    Note over C: 切 PRX 模式
    Note over R: 解码后立即写 8 路 CCR<br/>首帧放行 CCER 输出
    Note over R: 切 PTX 模式
    R-->>C: TELEM 心跳 5B（batt/lq_up/hop_echo）
    Note over R: 切回 RX，提前守听 ch(n+1)
    Note over C: PRX 收窗 timeout=1.2ms<br/>收到则更新 LQ；每拍结束 hop++
```

- 接收机收到 CTRL 后等待 `REPLY_GUARD=300µs` 再发心跳；主站 TX 后立即切 PRX 收心跳，超时 1.2ms。
- 主站每拍必发一帧（CTRL 或 CFG）；`hop_count` 为发送拍序号，两端以帧头为准；每拍结束 `hop++`。

### 1.3 CFG 下发（failsafe 预设）

```mermaid
sequenceDiagram
    participant C as 遥控端(主站)
    participant R as 接收机(从站)
    Note over C: 触发：链路 up 边沿 / 断链>2s 恢复 / 换模型
    C->>R: CFG 19B（占当前拍，不等心跳）
    R->>R: 刷新 failsafe 基准；预设变化才写 Flash
    Note over C,R: 下一拍恢复 CTRL（hop+1），rx 按 §1.5 追帧对齐
```

- CFG 无 ACK，靠幂等保存；发送失败保持 pending，下一拍重试；rx 写 Flash 失败 `cfg_fail++` 并沿用旧预设。

### 1.4 BIND 绑定握手（固定信道 0 / 地址 `#YUJ#`）

```mermaid
sequenceDiagram
    autonumber
    participant C as 遥控端(主站)
    participant R as 接收机(从站)
    Note over R: 上电 5s 内按 PB11 进入 ch=0<br/>30s 无有效交互退出；运行中长按 PB11≥10s 解绑
    Note over C: 菜单发起，暂停 4ms 控制拍
    loop 最多 5 轮（轮间 1s），每轮最多 40 次尝试
        C->>R: 1 REQUEST（随机 addr + seed + txid）
        R->>R: 仅 RAM 暂存 pending<br/>不写 Flash/不应用
        R-->>C: 2 ACCEPT（回传 addr/seed/txid）
    end
    Note over C: 收到匹配 ACCEPT：NVS 保存模型绑定 → bind=ok
    C->>R: 3 CONFIRM（txid 回传，重发多次）
    Note over R: 校验 pending（2s 超时丢弃）<br/>收到 CONFIRM 才写 Flash 并应用新配置
    Note over C,R: 双方切换到新随机 addr/seed → 按 §1.5 重新建链
```

- 每轮 `40×(TX+50ms 收窗+100ms 间隔)≈6s`；5 轮均失败 `bind=timeout`，core 恢复原配置；rx 30s 无有效请求退出，pending 未确认不覆盖旧绑定。
- 三次握手借鉴 TCP：`txid` 防串包；ACCEPT/CONFIRM 丢失时按同一 `txid` 重发；只有完成确认的一方才提交新绑定（旧绑定失败时保留）。
- REQUEST 随机值约束：5B addr 不得为全 0 或 `#YUJ#`；seed、txid 不得为 0。生成与校验规则统一实现在 `yuj-common`（`yj_link_bind_params_generate` / `yj_link_bind_params_valid`），两端复用。

### 1.5 建链与失步重同步

```mermaid
flowchart LR
    SW["失步或上电<br/>全信道扫频 2..121<br/>1550µs/信道，一轮约 186ms"]
    SYNC["同步<br/>执行 CTRL 并回心跳<br/>以到达时刻锚定，守听 H+1"]
    PRED["漏帧预测<br/>按 4ms 周期从锚点直接算下一拍<br/>1.5ms 保护窗，不累积误差"]
    SW -->|收到有效 CTRL hop=H| SYNC
    SYNC -->|下一拍收到| SYNC
    SYNC -->|漏帧| PRED
    PRED -->|收到帧并重新锚定| SYNC
    PRED -->|超过 400ms 无有效帧| SW
```

- **未绑定态不建链**：core 当前模型无绑定不发 CTRL/CFG；rx 无有效绑定配置不接收控制帧、不输出，仅允许 BIND 握手配对。绑定成功后两端使用随机 5B 地址 + 随机 seed 进入上述链路。

## 2. 帧格式

**统一模型**：每帧首字节的高 4bit 是帧类型，低 4bit 随类型定义；多字节整数一律小端；11bit 通道类字段为 **LSB-first 连续位流**。协议 v3 共 4 种帧类型，覆盖控制、遥测、配置、绑定四类交互：

> **上行**：遥控端 → 接收机
> **下行**：接收机 → 遥控端
> **双向**：遥控端 ↔ 接收机

| type（高4bit） | 名称 | 方向 | 长度 | 低4bit / 首字节 | 详述 |
|---|---|---|---|---|---|
| 1 | CTRL 控制帧 | 上行 | 19–25B（无 cmd 19B） | flags：低电/严重低电/输入过期 | §2.1 |
| 2 | TELEM 遥测帧 | 下行 | 5B（当前心跳） | 预留，本版恒 0 | §2.2 |
| 3 | CFG failsafe 预设 | 上行 | 19B | 预留，本版恒 0 | §2.3 |
| 4 | BIND 绑定握手 | 双向（固定信道/地址） | 19B | msg：1=request / 2=accept / 3=confirm | §2.4 |

> 遥测帧为分类型轮播的容器，当前只定义 type=2 心跳；GPS/串口透传片为后续扩展，尚未占用类型号。

### 2.1 CTRL：控制帧 | 上行（每帧必发，19–25B（无命令 19B））

| 偏移 | 字段 | 说明 |
|---|---|---|
| 0 | type(高4bit) + flags(低4bit) | type=1；flags：bit0 低电 / bit1 严重低电 / bit2 输入过期 |
| 1 | hop_count | 跳频拍号（跳频帧序号）。8bit 循环 |
| 2–18 | channels 12×11bit | 值 = 通道(-1000..+1000) + 1000 → 0..2000；**LSB-first 连续位流**，ch0 起自 bit0 |
| 19–24 | cmd | 0–6B，按帧类型解释；无命令时帧长 19 |

> **当前控制帧类型仅承载 12ch（偏移 2–18 固定）。** 未来 10–16ch 板沿用同一架构（通道数据结构 + 输出映射表参数化），但需**新增帧类型或 bump `YJ_PROTOCOL_VERSION`** 以携带 16ch/22B channels——不是零改动。

**协议版本 2** 新增两种 19B 帧（高位类型 3/4）；**版本 3** 在 BIND 帧启用 txid 与 CONFIRM（第三次握手 ACK），CTRL/TELEM/CFG 帧格式不变。

### 2.2 TELEM：遥测帧 | 下行（每帧应答，分类型轮播）

| 帧类型（高4bit） | 内容 | 频率 | 状态 |
|---|---|---|---|
| 2 心跳 | 见下表（5B） | 每帧，250Hz 冗余 | **v2 已定义，v3 不变** |
| GPS 片 | 片号 + 6B 数据 | 分片轮播，10Hz 足够 | 后续扩展，未定义类型 |
| 串口透传片 | 片号 + 数据 | 轮播 | 后续扩展，未定义类型 |

心跳帧位级：

| 偏移 | 字段 |
|---|---|
| 0 | type(高4bit)=2 + flags(低4bit)：**低 4bit 全部预留，本版恒 0** |
| 1–2 | 电池电压，0.01V，小端 |
| 3 | 上行 LQ（0–100） |
| 4 | hop echo |

### 2.3 CFG：failsafe 预设下发 | 上行（19B）

| 偏移 | 字段 | 说明 |
|---|---|---|
| 0 | type(高4bit)=3 + 预留(低4bit)=0 | |
| 1 | seq | 预留（本版无 ACK/去重，靠幂等保存） |
| 2–18 | failsafe us 12×11bit | raw = us−1000（us 1000..2000）；**LSB-first 连续位流**，ch0 起自偏移 2 的 bit0；raw>1000 视为非法帧 |

> 偏移 2–18 共 132bit；偏移 18 仅低 4bit 有效，高 4bit（通道区末尾 4bit）**保留 0**：编码补 0，解码不校验。

### 2.4 BIND：绑定握手 | 双向（固定信道/地址，19B）

| 偏移 | 字段 | 说明 |
|---|---|---|
| 0 | type(高4bit)=4 + msg(低4bit) | msg：1=request，2=accept，3=confirm（v3） |
| 1–5 | addr | 设备地址 5B（= `YJ_LINK_ADDR_LEN`） |
| 6–9 | seed | 跳频种子，uint32 小端 |
| 10–13 | txid | 绑定事务 ID，uint32 小端；REQUEST/ACCEPT/CONFIRM 原样回传（v3） |
| 14–18 | 预留 | 固定补 0 |

> 绑定期固定 `YJ_LINK_BIND_CH`（=0）与 `YJ_LINK_BIND_ADDR`（`#YUJ#` = 0x23 59 55 4A 23）。

## 3. 跳频（FHSS）

| 项 | 设计 |
|---|---|
| 信道 | 2–121（120 个） |
| 公式 | `channel = 2 + (xorshift32(seed + (hop+1)×0x9E3779B9) mod 120)`；其中 xorshift32 为 `x ^= x << 13; x ^= x >> 17; x ^= x << 5`，全部按 uint32 运算（mod 2^32） |
| 序列 | 伪随机信道序列，**种子绑定时写入**，两端共享 |
| 对齐 | 帧头 hop_count，接收机发现跳变即重新对齐（失步自愈） |
| 耗时 | nRF24 切信道 ~130µs，占 4ms 周期 3% |

## 4. 信号质量：LQ（非 RSSI）

nRF24L01+ **无真 RSSI 寄存器**（仅 1bit "-64dBm 以上"标志），因此：**LQ = 1s 窗口实收帧数 / 应收帧数**，双向独立统计——遥控端测下行（屏显）、接收机测上行（放心跳帧回传）。

**LQ 窗口 250 帧（1s）**，四舍五入到整数百分比。

## 5. 失控保护（Failsafe）

| 项 | 设计 |
|---|---|
| 触发 | 接收机 **500ms（可配）** 未收到有效帧 |
| 动作 | 所有通道输出预设安全值（油门最低/保持中位，**逐通道可配**） |
| 上电 | 未收到信号前**不输出** |
| 配置下发 | 遥控端按模型推送到接收机存储（换模型重推），跟模型走、断电不丢 |

## 6. 绑定与多机

| 项 | 设计 |
|---|---|
| 流程 | 遥控端菜单发起 → 固定信道+固定地址（`#YUJ#`）三次握手（REQUEST/ACCEPT/CONFIRM）→ 接收机确认后写 Flash、遥控端写 NVS；运行中长按 PB11 ≥10s 解绑 |
| 绑定表 | 遥控端存「模型 ↔ 接收机」，切模型自动对应对端，**一控多机** |
| 硬件 | 接收机独立绑定键（PCB 已预留）：上电 5s 内按进入绑定；任意时刻长按 ≥10s 解除绑定 |
| 边界规则 | rx 任意时刻最多保存 1 个绑定（解绑/重绑后旧绑定立即失效）；core 每个模型最多保存 1 个 rx 绑定（解绑/重绑后旧绑定失效，旧模型记录不自动清理）；未绑定两端不建立正常链路 |
