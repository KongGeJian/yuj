# 联调验收清单 - acceptance-checklist.md（joint）

> 现状（2026-12-11）：core 服务层/UI/设备检测&校准与 core↔rx 链路 P3–P5、rx P2–P5 均已实现。待双板 joint 按本清单逐项验证。

> 作用域：**双板联调**（yuj-core ↔ yuj-rx）与跨模块验收；单端项见 [yuj-core](../yuj-core/docs/acceptance-checklist.md) / [yuj-rx](../yuj-rx/docs/acceptance-checklist.md) 清单。
> 生命周期与 [todo.md](todo.md) 一致：通过后回写 PRD/protocol/system-design，完成项按 todo 生命周期删除。

## 0. 进入条件与顺序

1. [core 单端清单](../yuj-core/docs/acceptance-checklist.md) 全绿；
2. [rx 单端清单](../yuj-rx/docs/acceptance-checklist.md) 全绿；
3. 进入本清单：**先链路联调（§1），再整机交互（§2）**。

## 1. 链路（PRD §4 验收 #1/#2/#3）

| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| J-1 | 250Hz 稳定 | core `tx` 每秒 +250；rx `frames` 每秒 ≈250（2s 打印≈500）；LQ 双向 ≥98%（打印遮挡下 ≈99） | |
| J-2 | 跳频 | 两端 `ch` 均在 2–121 按序列变化（不要求同刻相等）；hop 递增 | |
| J-3 | 失步自愈 | 拔 core ≥20ms 再恢复：rx 扫频恢复 ≤2.3s；`echo_mismatch` 保持 0 | |
| J-4 | failsafe | 关/断 core ≥500ms：rx 各通道回预设（油门 1000），PC13 250ms 翻转（2Hz）；恢复后跟随 | |
| J-5 | 绑定 | rx 上电按 PB11 5s → core 主界面 A 页按 A 发起绑定（`bind=1→2 valid=1`，最多 5 轮）→ 双方保存；双端重启保持；换 core 重绑 | |
| J-6 | CFG 下发 | 首次链路 up 后 rx 收到预设（`cfg_fail=0`）；掉链 >2s 后重新 up 再下发 | |
| J-7 | 观测一致性 | 文档中的日志字段与两端实际输出逐字一致（[link-test.md](link-test.md) §3） | |

> **与单端清单的分工**：J-4~J-6 判**双端结果**（对端恢复、双端落盘/重启保持）；对应的 rx 本端行为（日志字段/示波器/落盘）在 [rx 清单](../yuj-rx/docs/acceptance-checklist.md) R-5/R-9/R-10，按此分工避免重复测试。

## 2. 整机交互

| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| J-8 | 摇杆→载具 | rx PA0–PA7 脉宽随 A 页面镜像实时变化 | |
| J-9 | UI 链路信息 | 状态栏 LQ/在线状态随断链切换；B 页仪表同步 | |
| J-10 | 低电联动 | 遥控端低电事件 → 提示音 + RGB 状态灯（无震动）；rx 心跳电压同步显示（**原型 rx 无分压，batt=0；电压项随整机板 ADC**） | |
| J-11 | 模型绑定 UI 与持久化 | 模型设置→绑定：显示当前模型绑定状态/地址/种子；A 发起绑定、解除绑定；绑定成功后切模型对端跟随、重启保持 | |
| J-12 | 链路灯效 | 绑定中蓝快闪 4Hz；链路在线常绿；断链回到未连接蓝呼吸 2s | |
| J-13 | 链路断开反馈 | 链路在线后断链：core 长震 300ms + 降调提示音；故障日志不记录链路断开 | |

## 3. 记录规范

- 每项填写：通过/失败 + 距离 + 现象 + 关键数值 + 时间
- 通过后回写：[PRD §5](prd/PRD-stage-1.md)、[protocol.md](protocol.md)（如时序调整）、[system-design](../yuj-core/docs/system-design.md)
