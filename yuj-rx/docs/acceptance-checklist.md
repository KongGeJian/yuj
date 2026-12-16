# 接收机验收清单 - acceptance-checklist.md（yuj-rx）

> 作用域：yuj-rx 独立功能（Blue Pill + E01）。联调项见 [总清单](../../docs/acceptance-checklist.md)；遥控端项见 [yuj-core/docs/acceptance-checklist.md](../../yuj-core/docs/acceptance-checklist.md)。
> 联调详细步骤与日志判读见 [link-test.md](../../docs/link-test.md)；生命周期与 [todo.md](../../docs/todo.md) 一致。
> **分工**：R 项只判 **rx 本端行为**（日志/示波器/落盘），双端指标归 [joint J-x](../../docs/acceptance-checklist.md)；R-5/R-6/R-7/R-9/R-10 需 core 作激励源（步骤见 link-test §4/§5）。

## 0. 烧录与启动

- [ ] 按 getting-started §6 烧录（`STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.hex -rst`）后复位，串口 115200 打印 boot banner 与 2s 心跳行
- [ ] PC13 心跳 1Hz；IWDG 不误复位

## 1. 外设独立功能

| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| R-1 | 8 路 PWM | `pwm all 1000/2000` → 8 路示波器 1/2ms、50Hz；预装载下周期生效 | |
| R-2 | nRF24 自检 | `radio` → STATUS=0x0E、CONFIG=0x08、RF_CH=0x02（上电默认） | |
| R-3 | PWM 门控（INIT） | 上电未收到有效控制帧时 PA0 无脉冲 | |
| R-4 | CFG 预设落盘 | 收到 CFG 后 `cfg_fail=0`；断电重启预设保持 | |
| R-5 | 绑定模式 | 上电按住 PB11 5s：PC13 4Hz；30s 无 REQUEST 自动退出 | |
| R-6 | 绑定持久化 | 绑定后重启仍使用新地址/种子（换 core 需重绑） | |
| R-7 | 扫频自愈 | 与 core 断开 >400ms 后恢复 ≤2.3s（`ch` 轮转、`frames` 恢复） | |
| R-8 | 心跳时隙 | `hb_tx` 每秒 ≈250、`hb_fail≈0`；`lq_up≈99`（2s 打印遮挡） | |

## 2. failsafe（接收机执行）

| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| R-9 | 超时触发 | 断开 core ≥500ms → PA0=1000µs（其余 1500），PC13 1Hz | |
| R-10 | 恢复 | 重新收到有效帧立即跟随控制量 | |
| R-11 | 极端 | IP/主站重启期间不过冲、不失控 | |

## 3. 记录规范

- 每项填写：通过/失败 + 现象 + 关键数值 + 时间
- 失败项回写 pcb/system-design/law 并转 todo
