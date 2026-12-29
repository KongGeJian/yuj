# 项目总规范 - law.md

> 只写本项目特化内容；各模块增补规范见 `yuj-<x>/docs/ai-coding/law.md`（只写增补，不重复本文）。

## 1. 代码规范

### 1.1 语言与工具

| 项 | 规定 |
|---|---|
| 语言 | C（**yuj-core 由 IDF 6.1 以 `gnu23` 编译，但只写 C11 兼容特性**，避免两端分叉；yuj-common / yuj-rx 用 C11） |
| 格式化 | clang-format 统一，仓库根 `.clang-format`，提交前格式化 |
| 编译 | `-Wall -Wextra -Werror`，警告即错误（vendored 第三方源码可 `-w`，见各模块 law） |
| 构建 | **统一 CMake**：core 经 `idf.py`（ESP-IDF 本身即 CMake）；rx 纯 CMake；不引入其它构建系统 |

### 1.2 命名

| 对象 | 约定 | 示例 |
|---|---|---|
| yuj-common / yuj-core / yuj-rx 符号 | `yj_` / `yjc_` / `yjr_` 前缀 + snake_case；**仓库/文件名保留 `yuj-`** | `yjc_radio_send()` |
| 类型 | `_t` 后缀 | `yj_frame_type_t` |
| 宏/常量 | 全大写 | `YJ_PROTOCOL_VERSION` |
| 模块内结构 | **各模块自定** |  |
| 第三方源码 | 版本钉死、源码入库、单独目录（如 rx `Drivers/`），不改上游 |  |

### 1.3 错误处理

| 环境 | 风格 |
|---|---|
| yuj-core（ESP-IDF） | `esp_err_t` + `ESP_RETURN_ON_ERROR` |
| yuj-rx（裸机 + ST HAL） | HAL API 用 `HAL_StatusTypeDef`；自有 API 二值结果用 `bool`，多状态用具体枚举 |
| 中断上下文 | 永不阻塞、不打印，只置标志/写环形缓冲 |

### 1.4 测试纪律

| 层 | 要求 |
|---|---|
| yuj-common | 纯逻辑 Host 桌面单测（帧编解码/跳频/LQ），零平台依赖 |
| 软件模块 | 关键服务（链路调度/failsafe/校准）单测用可注入替身 |
| 提交前 | 相关单测全绿才可 commit |

### 1.5 自解释代码

- 硬件参数注明单位与依据（datasheet / 原理图 / 实测日期）
- 注释补硬件/协议背景。

| 反例 | 正例 |
|---|---|
| `/* 设置背光 */ io_backlight_set(true);` | `/* TCA9555 上电默认输入态：背光必须由固件点亮 */` |
| `/* 延时 300ms */ vTaskDelay(...)` | `/* 颜色切换留出肉眼可见时间 */` |
| `uint8_t grb[3] = {g, r, b}; /* 数组 */` | `/* WS2812B 数据顺序是 GRB，不是 RGB */` |

### 1.6 跨端统一与分层抽象

- **同概念同表达**：同一业务概念在 `yuj-common` / `yuj-core` / `yuj-rx` 使用同一语义、类型、命名；同义的状态/快照/CLI 字段两端同名同义（如 `up`、`up_bad`、`hop`、`ch`、`lq_up`、`live`、`bind`），禁止近义词并存。
- **状态集合用枚举**：有限状态/模式/结果用 `typedef enum { ... } xxx_t`；两端共享的定义放 `yuj-common`（如 `yj_link_bind_state_t`），禁止一端 `enum` 一端 `#define` 表达同一状态。`#define` 只用于编译期常量、位掩码、默认值。
- **分层职责**：`yuj-common` 只放跨端类型/枚举/纯逻辑；HAL/驱动只封硬件；服务模块管业务状态、API、快照与周期调度；APP/UI/CLI 只做编排/展示/命令适配，不重复业务逻辑、不绕过服务 API 直接操作外设。
- **例外边界**：平台/硬件/资源/生成代码/ISR/第三方约束（如 `esp_err_t` vs HAL、ISR 禁止阻塞、CubeMX 生成区）可偏离默认风格，但须限制在适配层并在模块 `law.md` 或代码注释说明；共享语义不得单端私改。

## 2. 架构铁律（违者 PR 拒收）

1. **依赖单向**：`yuj-common ← yuj-core / yuj-rx`；common 禁止 include 任何模块文件与平台头（esp_*/stm32f1xx_*）。
2. **协议双端同步**：帧格式改动必须双端同改并 bump `YJ_PROTOCOL_VERSION`，两端构建期断言一致。
3. **抽象层不穿透**：core 经 `hal_<域>` 抽象（射频/显示/ADC/IO/音频/马达/IMU，上层不 include 驱动头或操作寄存器）；rx 经 ST HAL/LL（业务代码不直接操作寄存器，初始化只写在 `MX_*_Init`/`*_hal_msp.c`）。
4. **扩展不侵入**：游戏一模块一 .c 注册制；换射频模块只改对应驱动/HAL 参数表，不动链路协议与业务逻辑。
5. **共享方式**：core/rx 以源码级相对路径引用 `../yuj-common`，不复制、不包管理。

## 3. Git 规范

### 3.1 分支与 Commit

| 项 | 规定 |
|---|---|
| 分支 | `main`（稳定可烧录）/ `[feature|fix]/<日期>/<scope>-<desc>`（日期 YYYYMMDD，如 `feature/20261104/schematic`） |
| Commit | `type(scope): 一行描述`；type = feat/fix/refactor/docs/test/chore/hw(硬件)；scope = common/core/rx/docs/pcb |
| 节奏 | 一个最小可验证改动（测试+实现）一次 commit，不攒大包 |
| Tag 版本 | **v0.x = 阶段性里程碑（未交付）**，记录一段工作（如 v0.3-pcb-3d、v0.4-core）；**v1.x+ = 可交付版本**（阶段验收达成，如 v1.0-stage1）；tag 用 annotated，打在 main 合入提交上 |

### 3.2 PR 检查单

- [ ] 单测全绿，`-Werror` 无警告
- [ ] 动 `yuj-common/` → core + rx 双端构建通过（CI 强制）
- [ ] 动帧格式 → 双端同改 + `YJ_PROTOCOL_VERSION` bump
- [ ] 动硬件设计（`hw/`）→ `docs/parts.md` / `docs/pcb.md` / 模块文档同步
- [ ] 新公共符号带 `yj_` 前缀且头文件有注释契约
- [ ] 无铁律违规（依赖方向 / HAL 穿透）
- [ ] 跨端状态/字段/错误码同源同型同命名（共享定义在 `yuj-common`），无重复业务逻辑
- [ ] 文档一致性：父子/同层文档无矛盾，旧命名/旧版本号已清零（§5.3 自检）

## 4. 版本规范

| 版本 | 归属 | 规则 |
|---|---|---|
| `YJ_PROTOCOL_VERSION` | 链路协议（yuj-common 定义） | 独立演进，双端构建期断言一致；纪律见 [yuj-common 模块规范](../../yuj-common/docs/ai-coding/law.md)，历史记录见 [version-log.md](../../yuj-common/docs/version-log.md) |
| 模块版本 | yuj-core / yuj-common / yuj-rx **各自独立** | **语义化 x.y.z**：不兼容改动 x+1，新增功能 y+1，修复 z+1 |

- **协议版本与模块版本互不绑定**：协议不常改，模块迭代频繁，各自独立 bump。
- 模块版本定义于各自构建工程（IDF / CMake project VERSION），系统设置 → 关于页展示；协议仅展示版本号、无构建编号。

## 5. 文档规范

### 5.1 写作约定

- 本仓库是 Markdown为主，强调用**加粗**；风险/待核对项用 `⚠️` 标出。
- **层级职责**：**总设计是全局蓝图：以需求目标为出发原点，只写大纲式/概括式/全局性结论与约束，不关注子项目/系统的具体实现**；各子项目/系统负责自己的详设和落地。
- **引用方向**：**父文档只定结论/约束，不引用子文档**；子文档向上声明继承来源；同层/支撑资料可互引；`README.md` / `CLAUDE.md` / `docs/index.md` 等导航文档例外。
- **冲突处理**：发现文档/设计冲突时先抛出问题，由负责人决定修改需求、总设计或子项目方案；**不得在下层擅自静默变更上层文档，或违背上层文档**。
- **跨文档一致性**：**所有文档之间保证一致，尤其是父子关系文档**：父文档定结论，子文档引用不复制；任一侧改动后回扫关联文档，矛盾以上层真源为准并同步修正。

### 5.2 统一格式

| 项 | 规定 |
|---|---|
| 标题编号 | 数字分级：`1.` → `1.1` → `1.1.1`（H2 起） |
| 防冗余 | **一个事实只在一处定义（单一真源）**，他处链接指向；README/index 等总领导航文档例外 |
| **硬件文档禁位号** | `parts.md` / `pcb.md` **不记元件位号**（EDA 随机分配，写入即漂移）——只记：关键连接点、连接拓扑（链路/电源树图）、器件选型与参数。位号归属 hw 原理图/PCB 本体 |

### 5.3 文档结构与变更同步

| 位置 | 读者 | 放什么 |
|---|---|---|
| 根 `README.md` | 人 | 项目/模块介绍与使用指引，可引导人查阅 docs |
| `CLAUDE.md` | Agent | 统筹入口（总领例外） |
| `docs/prd/` | 人 + Agent | 阶段 PRD（需求单一真源：目标/范围/验收/边界） |
| `docs/` | 人 + Agent | 跨模块：架构/UI、协议、选型、PCB 设计要点、todo、datasheet、联调手册、总规范 |
| `hw/` | 人 + Agent | **硬件单一真源**：嘉立创EDA 工程（原理图 / PCB / panel） |
| `yuj-<x>/docs/` | 人 + Agent | 模块独有设计 + `ai-coding/law.md` 增补规范 |
| `docs/ai-coding/` | Agent | 面向 Agent 的规范（项目总规范 + 模块增补） |

> **README 与 docs 是两条并列线**：README 面向人，可链接 docs；docs 面向人和 Agent，**不得反向链接 README**；`docs/ai-coding/` 面向 Agent。

| 改动 | 必须同步 |
|---|---|
| 阶段需求 | `docs/prd/PRD-stage-<N>.md`（先改 PRD 再动工） |
| 协议帧格式 | `docs/protocol.md` + 双端代码 + 版本 bump（按 [yuj-common 规范 §2](../../yuj-common/docs/ai-coding/law.md)，同一 PR） |
| 元件/模块选型 | `docs/parts.md`（数据手册入 `docs/datasheet/`） |
| PCB 决策 / 硬件设计 | 硬件真源 `hw/`（原理图/PCB，工程改动本身）；设计要点/约束写入 `docs/pcb.md`（指导 hw 落地） |
| 新增待办 | `docs/todo.md`（按 §5.4 生命周期管理） |

**一致性自检（改动后按层回扫）**：

| 层 | 检查范围 |
|---|---|
| 最外层 | 根 `README.md`、`CLAUDE.md`、`docs/`（index/architecture/protocol/parts/pcb/todo/PRD） |
| 子项目层 | `yuj-core` / `yuj-rx` 的 `README.md` + `docs/`（getting-started/project-skeleton/system-design/ai-coding） |
| 代码层 | 文档中的引脚/命令/宏/版本/文件名与代码一致 |

- 父文档（PRD → 总设计蓝图 → 子项目详设）结论变更时，逐层向下核对；子文档不得与上层矛盾，也不得反向复制上层内容
- 总设计只给蓝图/全局约束，子项目负责落地；跨层冲突先提出问题由负责人裁决，不在文档中自行静默改上层
- docs 内部（index ↔ 各文档）的链接、命名、术语、版本号保持一致；README 与 docs 并列且 README 只单向引导，docs 不反链 README
- 命名/版本/清单类改动（如 self-test、tag 规则）必须全仓检索旧称并清零

> **验收清单是临时态文档**：联调/单端验收清单（如 `docs/acceptance-checklist.md`，存在时）归 [todo.md](../todo.md) 生命周期管理，不属于主文档体系（不纳入文档地图/依赖表）；通过项回写设计文档并删除，全部验收完成交付后清空删除。

### 5.4 todo 生命周期

`docs/todo.md` 是唯一的执行台账，条目生命周期为**产生 → 搁置 → 消灭**，todo 不是归档处，杂乱即违规。

| 阶段 | 动作 |
|---|---|
| **产生** | 发现待办即刻记录入 todo.md，归入对应小节；一句话说清「做什么 + 什么条件下推进」，不展开细节 |
| **搁置** | 明确不马上做的，标注状态与**触发条件**（如「随接收机整机板」「屏到货」），保持在文件中 |
| **消灭** | 完成或取消时**从 todo.md 删除该条**，结果按需归位：选型结论→`parts.md`、硬件决策→`pcb.md`、协议→`protocol.md`、实施进度→`PRD-stage-<N>.md` |

| 纪律 | 说明 |
|---|---|
| 只留活账 | 文件里只存在「待办中」和「已标注搁置」两种条目；勾选 `[x]` 后仍留在文件=违规 |
| 结果归位 | 删除条目前先想清楚结论落到哪份文档；无处可去的结论说明文档体系有缺口 |
| 不重复记账 | 与 parts.md 状态列、PRD 等重叠的信息以最贴近现场的文档为准，todo 只挂「未完成」 |
| 定期清淤 | 阶段收尾时全量过一遍，消灭已过期条目 |

## 6. 术语与关键词（全项目）

> 同一概念全项目只用一种说法（代码/文档/提交信息一致）。

| 术语 | 统一用法 | 禁止 / 易混 |
|---|---|---|
| 遥控端 / 接收端 | `yuj-core` / `yuj-rx` 两个模块 | 用「发射机」「手柄」指代遥控端 |
| 主站 / 从站 | 链路角色：TDMA 发起 / 应答；与 TX / RX 同义 | 与「遥控端/接收端」混写 |
| 上行 / 下行 | **上行** = 遥控端→接收机（控制帧）；**下行** = 接收机→遥控端（遥测帧） | 反向使用 |
| 通道 | 控制帧 1–12；接收机 PWM 输出同编号 | 用「路」指代且不编号 |
| 节拍 | 4ms TDMA 周期（主站发起） | 与任务周期 / 采样周期混用 |
| 链路 | 绑定（bind）/ 跳频（FHSS）/ 失控保护（failsafe）/ LQ（收帧率） | 用 RSSI 指代 LQ |
| 状态 / 事件 / 快照 | 通用设计词汇：状态 = 持续量；事件 = 边沿一次性；快照 = 最新值拷贝 | 把持续状态做成事件；把高频数据做成事件 |
| 符号前缀 | `yj_`（common）/ `yjc_`（core）/ `yjr_`（rx）；宏 `YJ_`；**仓库/文件名保留 `yuj-`** | `core_` |
| core | 仅指 **CPU 核** 与 **coredump** | 作为模块/符号前缀 |
| 设备检测 | 系统设置 → 设备检测&校准：外设逐项检测（原 self-test 能力）与校准；**不再有独立 self-test 模式** | “self-test”“bring-up demo”等旧称 |

- LQ: Link Quality（链路质量），项目里指链路层的收包成功率，不是信号强度（RSSI）。LQ = 1s 窗口内实收帧数 / 应收帧数 * 100 %
