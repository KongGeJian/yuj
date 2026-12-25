# 接收机验收清单 - acceptance-checklist.md（yuj-rx）

> 作用域：yuj-rx 独立功能（Blue Pill + E01）。联调项见 [总清单](../../docs/acceptance-checklist.md)；遥控端项见 [yuj-core/docs/acceptance-checklist.md](../../yuj-core/docs/acceptance-checklist.md)。
> **执行顺序：先于 joint**（本清单全绿后再进 [联调清单](../../docs/acceptance-checklist.md)）。
> 联调详细步骤与日志判读见 [link-test.md](../../docs/link-test.md)；生命周期与 [todo.md](../../docs/todo.md) 一致。
> **分工**：R 项只判 **rx 本端行为**（日志/示波器/落盘），双端指标归 [joint J-x](../../docs/acceptance-checklist.md)；R-5/R-6/R-7/R-9/R-10 需 core 作激励源（步骤见 link-test §4/§5）。
> **结果标记**：✅ 通过 ｜ 🟡 部分（软件/单端可验部分通过，其余待硬件或 joint）｜ ⬜ 未测。回填日期：2026-12-16。

> 记录规范：
> - 每项填写：通过/失败 + 现象 + 关键数值 + 时间
> - 失败项回写 pcb/system-design/law 并转 todo

## 0. 烧录与启动

- [x] 按 getting-started §6 烧录（`STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.hex -rst`）后复位，串口 115200 打印 boot banner 与 2s 心跳行
- [x] PC13 1s 翻转（2s 周期）；IWDG 不误复位
- [x] 串口输入稳定性：状态行打印期间连续输入不丢字符、不卡死（2026-12-16，RX 中断+128B 环形缓冲后复测）

## 1. 外设独立功能
pwm gate on
| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| R-1 | 8 路 PWM | 先 `pwmstat` 软件读回：PSC=71、ARR=19999、CCR 随 `pwm` 命令变化、INIT 时 CCER=0（门控关）；示波器：`pwm gate on` 后 8 路 20ms/50Hz，`pwm all 1000/2000` 验 1/2ms，测完 `pwm gate off` | ✅ 2026-12-16：软件读回通过（PSC/ARR/CCMR/CCR）；示波器通过——8 路 20ms/50Hz，`pwm all 1500/1000/2000` → 1.5/1/2ms，`pwm 5 1200` → PB6 1.2ms，预装载下周期生效；测后 `pwm gate off` 恢复 |
| R-2 | nRF24 自检 | `radio` → STATUS=0x0E（无挂起标志、RX FIFO 空）、CONFIG=0x0F（PWR_UP+CRC2B+PRIM_RX）、RF_CH 在 2–121（当前扫频/跳频信道；链路已初始化，非复位默认） | ✅ 2026-12-16：STATUS=0x0E、CONFIG=0x0F、RF_CH=0x2D(45)∈2–121（链路已初始化、扫频中） |
| R-3 | PWM 门控（INIT） | 上电未收到有效控制帧时 PA0 无脉冲 | ✅ 2026-12-16：INIT 下 `pwmstat` CCER=0、示波器 PA0 无脉冲；`pwm gate on` 对照出现 50Hz 波形，gate off 后恢复无脉冲 |
| R-4 | CFG 预设落盘 | 收到 CFG 后 `cfg_fail=0`；断电重启预设保持 | ⬜ 待 joint（需 core 下发 CFG） |
| R-5 | 绑定模式 | 上电按住 PB11 5s：PC13 4Hz；30s 无 REQUEST 自动退出 | ✅ 2026-12-16：进入绑定（`rx bind mode: ch=0`、`bind=1`、ch=0）；PC13 4Hz 目视确认；30s 自动退出（30s 行 bind=1 → 32s 行 bind=0 并回扫频） |
| R-6 | 绑定持久化 | 绑定后重启仍使用新地址/种子（换 core 需重绑） | ⬜ 待 joint（无 core 无法完成绑定） |
| R-7 | 扫频自愈 | 与 core 断开 >400ms 后恢复 ≤2.3s（`ch` 轮转、`frames` 恢复） | 🟡 2026-12-16：未同步扫频已观察（ch 在 2–121 变化）；断开/恢复时延待 joint |
| R-8 | 心跳时隙 | `hb_tx` 每秒 ≈250、`hb_fail≈0`；`lq_up≈99`（2s 打印遮挡） | ⬜ 待 joint（需控制帧） |

## 2. failsafe（接收机执行）

| # | 测点 | 预期 | 实测 |
|---|---|---|---|
| R-9 | 超时触发 | 断开 core ≥500ms → PA0=1000µs（其余 1500），PC13 250ms 翻转（2Hz） | ⬜ 待 joint |
| R-10 | 恢复 | 重新收到有效帧立即跟随控制量 | ⬜ 待 joint |
| R-11 | 极端 | IP/主站重启期间不过冲、不失控 | ⬜ 待 joint |

