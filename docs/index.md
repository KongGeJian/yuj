# 文档地图 - index.md

## 1. 必读

| 文档 | 内容 | 场景 |
|---|---|---|
| [prd/PRD-stage-1.md](prd/PRD-stage-1.md) | 阶段一需求单一真源（目标/范围/验收/边界） | 开工前对齐目标、需求变更 |
| [architecture.md](architecture.md) | 系统架构、软件分层、UI/交互设计、风险 | 了解全貌 |
| [protocol.md](protocol.md) | 链路协议契约（帧格式/TDMA/FHSS/failsafe/绑定） | 改协议、写软件 |
| [core-外观布局.drawio](core-外观布局.drawio) | 遥控终端外观布局**草稿示意**（正面/背面/顶面/底面，虚线=投影） | 画板、结构设计 |
| [yuj-core_PCB_2026-11-24.pdf](yuj-core_PCB_2026-11-24.pdf) | PCB **实际布局定稿**（6 页） | 结构核对、打样 |
| [yuj-core_SCH_2026-12-02.pdf](yuj-core_SCH_2026-12-02.pdf) | 原理图快照（三页：主控/电源/外设） | 查电路、核对网络 |

## 2. 按需

**跨模块文档**：

| 文档 | 内容 | 场景 |
|---|---|---|
| [todo.md](todo.md) | 待办事项 | 每次开工前 |
| [parts.md](parts.md) | 元器件与成品模块选型库 + 采购/封装核对 | 采购、画封装 |
| [pcb.md](pcb.md) | PCB 设计要点 + 两板硬件详设（引脚/布局/电源/接口） | 画板、硬件设计 |
| [datasheet/](datasheet/) | 元件数据手册/规格书（pdf/图片/文本，文件名=型号） | 设计校验 |

**模块独有文档**：

| 文档 | 内容 | 场景 |
|---|---|---|
| [yuj-common/docs/](../yuj-common/docs/) | 协议实现纪律增补 | 协议库开发 |
| [yuj-core/docs/](../yuj-core/docs/) | 遥控端增补规范 | 遥控端开发 |
| [yuj-rx/docs/](../yuj-rx/docs/) | 接收机增补规范 | 接收机开发 |
