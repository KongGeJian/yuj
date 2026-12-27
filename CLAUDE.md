# YUJ（驭界）项目统筹入口 - CLAUDE.md

**YUJ** = DIY 多用途无线收发控制系统：多功能多载具控制终端（ESP32-S3）+ 接收机（STM32F103），2.4GHz nRF24 架构 TDMA 跳频链路。三阶段演进：基础遥控 → 电脑模拟 → 图传。

## 1. 阶段规划

| 阶段 | 交付 | 硬件 | PRD |
|---|---|---|---|
| 一 | 整机 PCB + 嵌入式软件框架：链路（跳频/failsafe/绑定）、双主界面、模型管理、校准、全按键交互、震动+音频反馈 | 首版整机板 | [PRD-stage-1.md](docs/prd/PRD-stage-1.md) |
| 二 | USB 双模式（HID + CDC 上位机）、蓝牙手柄、游戏大厅首 1–2 个 + 音效 | 无新硬件 | 届时另立 |
| 三 | 图传（独立子系统，连接器预留）、手机 Wi-Fi 显示、天气/NTP | 图传模块 | 届时另立 |

> **各阶段需求以 `docs/prd/PRD-stage-<N>.md` 为单一真源**（目标/范围/验收/边界），其余文档围绕 PRD 展开；防目标偏离。

## 2. 目录结构

```text
yuj/
├── CLAUDE.md            # 本文件：统筹入口
├── README.md            # 项目对外介绍
├── docs/
│   ├── ai-coding/law.md # 项目总规范
│   ├── index.md         # 文档地图
│   ├── prd/             # 阶段 PRD（需求单一真源，防目标偏离）
│   ├── architecture.md  # 系统架构 + UI/交互设计
│   ├── protocol.md      # 链路协议（两端共同）
│   ├── parts.md         # 元器件与成品模块选型库
│   ├── pcb.md           # PCB 设计要点（指导hw落地）
│   ├── acceptance-checklist.md  # 联调验收清单（单端在各子项目 docs）
│   ├── link-test.md       # 双板链路联调操作手册（步骤/日志判读）
│   ├── datasheet/       # 元件数据手册/规格书（文件名=型号）
│   └── todo.md          # 待办事项（执行台账）
├── yuj-common/          # 链路协议公共库（纯源码，双端软件共享）
│   └── docs/ai-coding/law.md
├── yuj-core/            # 遥控终端嵌入式软件（ESP-IDF + LVGL）
│   └── docs/
│       ├── ai-coding/law.md  # 遥控端增补规范
│       └── case-log.md       # 典型问题与排查记录
├── yuj-rx/              # 接收机嵌入式软件（STM32F103, CMake）
│   └── docs/ai-coding/law.md
└── hw/                  # 嘉立创EDA 工程（.eprj3 文件夹化，Git 友好）（硬件单一真源）
    ├── yuj-core/        # 遥控终端整机板（sch/pcb/panel）
    ├── yuj-rx/          # 接收机端整机板（sch/pcb/panel）
    └── review/          # 硬件设计评审记录
```

## 3. 规范体系（动手前必读）

> ai-coding 目录下面的文件是给AI阅读的（必要时AI可维护修改）。

| 规范 | 位置 |
|---|---|
| 项目总规范（代码/架构铁律/Git/文档） | [docs/ai-coding/law.md](docs/ai-coding/law.md) |
| 协议实现纪律 | [yuj-common/docs/ai-coding/law.md](yuj-common/docs/ai-coding/law.md) |
| 遥控端增补（任务优先级/LVGL 线程安全/内存） | [yuj-core/docs/ai-coding/law.md](yuj-core/docs/ai-coding/law.md) |
| 接收机增补（裸机/中断/PWM/flash） | [yuj-rx/docs/ai-coding/law.md](yuj-rx/docs/ai-coding/law.md) |

**架构铁律（全文见总规范 §2）**：
- ① 依赖单向 `common ← core/rx`；
- ② 协议改动双端同步 + 版本 bump；
- ③ HAL 不穿透。
