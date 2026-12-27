# 文档地图 - index.md

## 1. 必读

| 文档 | 内容 | 场景 |
|---|---|---|
| [prd/PRD-stage-1.md](prd/PRD-stage-1.md) | 阶段一需求单一真源（目标/范围/验收/边界） | 开工前对齐目标、需求变更 |
| [architecture.md](architecture.md) | 系统架构总设计（软件分层 / UI 交互 / 全局约束 / 风险） | 了解全貌 |
| [protocol.md](protocol.md) | 链路协议契约（帧格式/TDMA/FHSS/failsafe/绑定） | 改协议、写软件 |
| [core-外观布局.drawio](core-外观布局.drawio) | 遥控终端外观布局**草稿示意**（正面/背面/顶面/底面，虚线=投影） | 画板、结构设计 |
| [yuj-core_PCB_2026-11-24.pdf](../hw/yuj-core_PCB_2026-11-24.pdf) | PCB 布局快照（6 页；以 hw EDA 为准） | 结构核对、打样 |
| [yuj-core_SCH_2026-12-26.pdf](../hw/yuj-core_SCH_2026-12-26.pdf) | 原理图快照（三页：主控/电源/外设） | 查电路、核对网络 |

## 2. 按需

**跨模块文档**：

| 文档 | 内容 | 场景 |
|---|---|---|
| [todo.md](todo.md) | 待办事项 | 每次开工前 |
| [parts.md](parts.md) | 器件选型库 + 采购/封装核对 | 采购、画封装 |
| [pcb.md](pcb.md) | PCB 设计要点（布局摆放、参数选型、线宽、散热、干扰等） | 画原理图、画板、硬件设计 |
| [datasheet/](datasheet/) | 元件数据手册/规格书（pdf/图片/文本，文件名=型号） | 设计校验 |
| [acceptance-checklist.md](acceptance-checklist.md) | 联调验收清单（单端清单在各子项目 docs） | 烧录后逐项测验、联调 |
| [link-test.md](link-test.md) | 双板链路联调操作手册（步骤/日志判读/排障） | joint 联调执行 |

**模块独有文档**：

| 文档 | 内容 | 场景 |
|---|---|---|
| [yuj-common/docs/](../yuj-common/docs/) | 协议实现与版本纪律增补、[协议版本记录](../yuj-common/docs/version-log.md) | 协议库开发、协议版本追溯 |
| [yuj-core/docs/](../yuj-core/docs/) | 遥控端增补规范 | 遥控端开发 |
| [yuj-core/docs/case-log.md](../yuj-core/docs/case-log.md) | 遥控端问题与排查记录（精简） | 遥控端排查问题、复盘 |
| [yuj-core/docs/cli.md](../yuj-core/docs/cli.md) | 遥控端最小串口调试 CLI（兜底观测/点屏） | 启动异常、LCD 不亮时排查 |
| [yuj-rx/docs/](../yuj-rx/docs/) | 接收机增补规范 | 接收机开发 |
| [hw/review/](../hw/review/) | 硬件设计评审记录 | 追溯设计决策与偏差 |

## 3. 文档关系（层级与因果）

> 依赖方向：上层只定结论、不引用下层；下层声明继承来源。文档地图见上表。
>
> **层级职责**：总设计是全局蓝图——以需求目标为触发原点，只写大纲式/概括式/全局性结论与约束，不关注各子项目/系统的具体实现；子项目/系统负责自己的详设与落地。发现冲突先抛出问题，由负责人决定修改需求、总设计或子项目方案。

```mermaid
flowchart TB
    subgraph LAW[规范]
        LAW_TOTAL["ai-coding/law<br/>总规范"] --> LAW_MOD["yuj-*/docs/ai-coding/law<br/>模块增补"]
    end

    subgraph SEL[元件选型]
        direction LR
        PARTS["parts<br/>选型库"] <--> PURCHASE["datasheet/overview<br/>采购状态"]
    end

    subgraph ARCH[需求与架构]
        PRD["PRD-stage-N<br/>需求单一真源"] --> ARCHD["architecture<br/>系统架构总设计"]
        ARCHD <--> PROTO["protocol<br/>链路契约"]
    end

    subgraph HW[硬件]
        PCB["pcb<br/>设计要点/约束"] -. 指导落地 .-> SCH["hw 原理图<br/>EasyEDA"]
        SCH --> PCBLAY["hw PCB 布局<br/>EasyEDA"]
        SEL --> PCB
    end

    subgraph DES[子项目详设]
        CORESD["yuj-core<br/>system-design / project-skeleton"]
        RXSD["yuj-rx<br/>system-design / project-skeleton"]
    end

    subgraph ACC[验收]
        COREAC["yuj-core<br/>acceptance-checklist"] --> JOINT["acceptance-checklist<br/>双板联调清单"]
        RXAC["yuj-rx<br/>acceptance-checklist"] --> JOINT
    end
    
    ARCHD --> PCB
    ARCHD --> DES
    PROTO --> DES
    SCH -->|导出软件可见硬件能力| DES
    CORESD --> COREAC
    RXSD --> RXAC

    TODO["todo<br/>执行台账"]
    TODO -. 生命周期统辖 .-> ACC
    LAW -. 约束 .-> DES
```
