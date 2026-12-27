# yuj-core 模块规范 - law.md

> 只写本模块增补，其余见[总规范](../../../docs/ai-coding/law.md)。

## 1. 实时性（FreeRTOS）

> 任务优先级/栈/绑核的**具体数值**以 [system-design.md](../system-design.md) §1.2 为真源（`sdkconfig.defaults` 固化），本文只定约束。

| 规定 | 说明 |
|---|---|
| 优先级不得在代码里改 | 调整必须回改 `sdkconfig.defaults` + system-design，评审后生效 |
| 链路任务最高 | **任何新任务不得高于链路任务**；实时任务绑 core 1，UI/慢任务绑 core 0 |
| 实时路径禁令 | 链路/输入路径内禁止阻塞、打印、动态分配、PSRAM 访问 |

## 2. 线程与中断

| 规定 | 说明 |
|---|---|
| LVGL 线程安全 | 所有 `lv_*` 调用只在 UI 任务（或持 `lv_lock`）；其他任务经消息队列投递 |
| ISR 只置标志 | nRF24 IRQ 的 ISR 只写环形缓冲/标志，处理放下半部（TCA9555 INT 不接，全轮询） |
| 跨任务数据 | 走消息队列或双缓冲，**禁裸共享变量** |

## 3. 总线归属

> 分配表（SPI2=LCD / SPI3=nRF24 / I2C0=采样 / I2C1=IO）的设计要点见 [pcb.md §2.2](../../../docs/pcb.md)，最终以 `hw/yuj-core` 原理图为准；本文只定约束。

| 规定 | 说明 |
|---|---|
| 不得改挂 | 新外设先评估总线余量，**改分配必须回改 pcb.md 并经硬件评审** |
| SPI3 专用 | 不允许挂任何新设备（SD 卡、屏等），保证 nRF24 短事务不被长 DMA 排队 |
| I2C 拆双路不可合并 | 采样（ADS7828/MPU6050）与 IO（TCA9555）互不阻塞是拆分前提 |

## 4. 内存

| 项 | 规定 |
|---|---|
| 实时路径 | 链路任务/ISR 用内部 RAM（`IRAM_ATTR` 显式标注），**禁用 PSRAM** |
| PSRAM（8MB） | LVGL 双帧缓冲、字体、WAV、游戏素材、大图缓存 |

## 5. 存储（NVS）

- 模型实例/逐模型绑定/设置存 NVS，**带 schema 版本号 + 迁移函数**——固件升级必须保留用户已创建的模型（硬性要求）。
- 新持久化键先登记命名空间清单，禁止散落魔法字符串。

## 6. 组件结构（ESP-IDF 组件）

> 总规范只要求「模块内结构自定」，本节是 core 的具体落地。

| 规定 | 说明 |
|---|---|
| 组件名 `<层>_<域>` | `board` / `hal_<域>` / `svc_<域>` / `app_<域>`（如 `hal_radio`、`svc_link`） |
| **分层定位** | **HAL（`hal_<域>`）= 面向板硬件的 API 抽象**：封装驱动/总线/寄存器/引脚与板级位定义，只暴露硬件能力（读写/配置/原语），不含业务策略/状态机/事件；可依赖 `board` 与平台驱动。**SVC（`svc_<域>`）= 面向上层应用的业务服务**：组合 HAL 与平台能力实现状态机/策略/持久化/事件发布，对上层提供业务语义 API；不 include 驱动头、不操作寄存器、不引用 `board.h` 位/引脚定义（SoC 基础设施如 NVS/OTA/分区可经平台 API 或 `svc_storage`）。**APP（`app_<域>`）= 界面/交互/编排**：只调 SVC 业务 API 与 HAL 能力（如显示/背光），不碰驱动。判定：换板/换芯片谁改 → HAL；需求/交互/策略谁改 → SVC/APP |
| 文件 | **基名 = 组件名**；多文件组件用 `<组件>_<职责>.c`（如 `svc_link_protocol_assert.c`）；组件内部共享放 `<组件>_internal.h`（不对外）；页面类组件可在 `src/pages/` 下以 `page_<域>.c` 组织（目录即组件内部命名空间） |
| 文件规模 | 单个逻辑 `.c` 建议 **≤1000 行**；超限按职责拆分（例：`app_ui` 拆为 `ui_pages.c`（路由/状态/主流程）、`ui_components.c`（公共控件）+ `src/pages/page_<域>.c`（`page_main` / `page_debug` / `page_model` / `page_settings` / `page_diag` / `page_calib` / `page_diag_test` / `page_stub`）+ `ui_internal.h`） |
| 页面接入（app_ui） | `ui_pages.c` 为路由器（全局按键/背光/模式/模态）；`src/pages/page_<域>.c` 导出 `ui_page_ops_t`（`enter/on_key/on_tick/hint/leave/modal_key`）并保持状态私有；公共控件放 `ui_components.c`；组件内部接口只放 `ui_internal.h` |
| 目录 | `components/<组件>/{include,src}`，每组件独立 `idf_component_register`，依赖用 `REQUIRES`/`PRIV_REQUIRES` 显式声明 |
| board 常量 | `BOARD_<DEV>_<PROP>`；引脚 `BOARD_<DEV>_PIN_<SIGNAL>`（`PIN_*` 为 GPIO 编号，如 `BOARD_LCD_PIN_SCK`） |
| 入口 | `main/` 只做初始化编排与自检，不放业务逻辑 |

## 7. 术语与关键词（本模块）

> 只列 yuj-core 专属；跨模块术语见 `总规范 §6`。

| 术语 | 统一用法 | 禁止 / 易混 |
|---|---|---|
| 摇杆 / 旋钮 / 轴 | 摇杆 = 万向回中；旋钮 = 连续电位器；轴 = 两者归一后的模拟输入（-1000..+1000） | 用「通道」指 ADC 轴 |
| 拨杆 / 按键 / 开关 | 拨杆 = 2/3 档；按键 = 微触；**开关专指电源开关** | 三者混用 |
| 采样 / 轮询 | 采样 = ADC 读；轮询 = TCA/GPIO 读 | 混用 |
| 快照 / 事件 / 队列 | 快照 = 下拉最新值（双缓冲+seq）；事件 = esp_event 边沿；队列 = feedback 动作 | 把 250Hz 轴值做成事件 |
| 按键事件 | `DOWN`（确认按下）/ `LONG`（满 600ms，一次）/ `UP`（确认抬起，带 `held_ms`） | `PRESS` 兼作状态；单独发 `SHORT`（由 `UP + held_ms` 派生） |
| 模板 / 模型实例 | 模板 = 车型预设；实例 = 具体载具（可命名、可删） | 单说「模型」不分两级 |
| 校准 / 标定 | 校准 = 零点/行程/EXPO；标定 = 电流/电压实测修正 | 混用 |
| 充电态 | `NONE / SLOW / FAST / FULL / FAULT`；快充 = TP5100（9V/12V），慢充 = IP2326（5V） | 「充电中」不分路径 |
| 组件前缀 | `board` / `hal_<域>` / `svc_<域>` / `app_<域>` | `srv_`（统一用 `svc`） |
| 组件名 | 小写下划线；基名 = 组件名 | 拼音、驼峰（类型除外） |

## 7. 文档

- `docs/case-log.md` 只收录典型/棘手问题；普通、易定位的问题与 bug 不记录。
