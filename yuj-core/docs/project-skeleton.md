# 工程骨架 - project-skeleton.md

> **Scope**：工程架构规划（图文并茂）——版本基线、目录结构、组件依赖与构建期强制、配置基线、质量线。
> **约束**：软件系统详设见 [system-design.md](system-design.md)；环境安装见 [getting-started.md](getting-started.md)。

## 1. 版本基线（兼容性锁定）

| 组件 | 版本 | 依据 | 兼容性约束 |
|---|---|---|---|
| ESP-IDF | **v6.1.1** | 官方文档 `.../esp-idf/zh_CN/v6.1.1/esp32s3/` 存在；[datasheet §ESP32-S3](../../docs/datasheet/ESP32-S3资料.md) 已指向 | — |
| LVGL | **9.6.0** | 官方组件仓库最新稳定版（9.6.0~1 为补丁） | esp_lvgl_port 要求 `>=8,<10` ✅ |
| esp_lvgl_port | **2.9.3** | 组件管理器锁定（dependencies.lock） | 要求 IDF `>=5.2`、LVGL `>=8,<10`；**上界未声明** ⚠ |
| ST7789 panel driver | **vendor 官方示例驱动**（`components/hal_display/src/st7789/`） | 组件仓库只有第三方实现（jbrilha 1.0.2 等，均未声明 IDF 6.x 兼容）；屏为自定义板，BSP 不适用 | 换屏只改命令表 = HAL 隔离 |
| ESP32-S3 模组 | **N16R8**：16MB Flash / 8MB OPI PSRAM | [parts.md](../../docs/parts.md) 已到货 | LVGL 缓冲走 PSRAM；SPI DMA 对 PSRAM 的对齐/能力见 §5 ⚠ |

**已知风险与退路**

| 风险 | 退路 |
|---|---|
| esp_lvgl_port 2.9.3 在 IDF 6.1.1 下编不过（上界未声明） | 它只封装 task + `lv_lock` + tick；退化为自写适配（约 30 行），LVGL 版本不变 |
| LVGL 9.6 与 esp_lcd 颜色格式/字节序差异 | RGB565 直通；首件屏实测校正，不提前引入转换层 |

## 2. 工程结构

### 2.1 最终目录结构

```text
yuj-core/
├── CMakeLists.txt              # 顶层：EXTRA_COMPONENT_DIRS=components + project()
├── sdkconfig.defaults          # 配置基线（§4.1；sdkconfig 是产物，已 gitignore）
├── partitions.csv              # OTA×2 3MB / NVS 96K / assets 9M / coredump 64K
├── main/                       # 入口组件：app_main.c（初始化顺序）+ cli.c（最小串口兜底 CLI）
├── components/                 # 自有组件：一模块一 component
│   ├── board/                  # 引脚表唯一真源（include/board.h）
│   ├── hal_radio/              # nRF24（SPI3）
│   ├── hal_display/            # ST7789 面板驱动（背光归 hal_io，LVGL 归 app_ui）
│   ├── hal_input/              # ADS7828 采样（I2C0）
│   ├── hal_io/                 # TCA9555 ×2 + 直连按键（I2C1）
│   ├── hal_audio/              # MAX98357A（I2S）
│   ├── hal_led/                # WS2812B（RMT）
│   ├── hal_motor/              # 震动马达（LEDC PWM）
│   ├── hal_power/              # 电池电压 ADC（GPIO1）
│   ├── svc_link/               # TDMA 4ms / failsafe / 绑定
│   ├── svc_input/              # 采样→去抖→校准→映射→通道快照
│   ├── svc_model/              # 模板/实例模型、逐模型绑定、当前模型快照
│   ├── svc_power/              # 充电状态机 / 电量 / 低电事件
│   ├── svc_feedback/           # 震动 + 提示音事件分发
│   ├── svc_led/                # LOGO RGB 灯（系统状态指示 + Logo 背光，状态仲裁 + 灯效）
│   ├── svc_storage/            # NVS + schema 迁移
│   ├── svc_diag/               # 设备检测/校准探测（I2C/MPU/NVS/nRF24）
│   ├── yjc_events/             # 事件基/payload 定义（头文件型组件）
│   ├── app_ui/                 # LVGL 页面体系：ui_pages.c（路由）+ ui_components.c（公共控件）+ src/pages/page_*.c
│   └── yuj-common/             # shim → ../../../yuj-common（不复制源码）
├── test_apps/                  # 跨组件集成测试（独立 IDF 工程；规划中）
├── managed_components/         # 【生成】组件管理器依赖，不手建不提交
├── build/                      # 【生成】编译产物
└── docs/                       # 骨架 / 快速上手 / 系统详设 / 规范增补
```

单组件统一布局（`test/` 可选，规划中）：

```text
components/<name>/
├── CMakeLists.txt
├── include/<name>.h   # 公共头（基名 = 组件名）→ INCLUDE_DIRS，跨模块唯一入口
├── src/<name>.c       # 入口实现；多文件组件用 <name>_<职责>.c
└── test/              # Unity 单测（idf.py -T <name> test，需上板）
```

### 2.2 组件目录来源与纪律

| 目录 | 谁生成 | 入库 | 纪律 |
|---|---|---|---|
| `main/` | 本项目 | ✅ | 只放组合根（`app_main`）；业务逻辑一律进 `components/` |
| `components/` | 本项目 | ✅ | 一模块一 component；**同名覆盖优先级最高**（见下），需改 IDF 内置组件时复制进来改 |
| `managed_components/` | 组件管理器 | ❌ | **禁手改**；版本由 `main/idf_component.yml` 声明、`dependencies.lock` 锁定（两者入库）；`idf.py reconfigure` 可重建 |
| `bootloader_components/` | 本项目 | ✅ | 仅在定制二级 bootloader 时创建；本项目用标准 bootloader，**不建** |
| `test_apps/` | 本项目 | ✅ | 跨组件集成测试；纯逻辑 Host 单测放 `yuj-common/`（CTest） |
| `build/` | 构建系统 | ❌ | 产物；已在 `.gitignore` |

**同名组件覆盖优先级**（IDF 官方规则，高 → 低）：

```text
components/ > EXTRA_COMPONENT_DIRS > managed_components/ > IDF_PATH/components
```

IDF 以 **component** 为发现/编译单元，`components/` 之外没有"源码根"概念；`src/test` 这类统一测试根不会被任何工具识别。测试必须跟组件走（`<component>/test/`）或独立 `test_apps/` 工程。

### 2.3 组件边界

**一模块一 component（当前 20 个 = 9 HAL/board + 8 svc + 1 app + yjc_events + shim），依赖靠 `REQUIRES` 编译期强制**——铁律①③从"评审靠人"变成"违者编译失败"。服务层划分见 [system-design.md](system-design.md) §2。

| component | REQUIRES（传递） | PRIV_REQUIRES（不外泄） |
|---|---|---|
| `board` | — | `esp_driver_gpio` |
| `hal_radio` | `board` | `esp_driver_spi`, `esp_driver_gpio`, `esp_timer` |
| `hal_display` | `board` | `esp_lcd`, `esp_driver_spi`, `esp_driver_gpio`, `freertos` |
| `hal_input` | `board` | `esp_driver_i2c`, `esp_timer` |
| `hal_io` | `board` | `esp_driver_i2c`, `esp_driver_gpio` |
| `hal_audio` | `board` | `esp_driver_i2s` |
| `hal_led` | `board` | `esp_driver_rmt` |
| `hal_motor` | `board` | `esp_driver_ledc` |
| `hal_power` | `board` | `esp_adc` |
| `svc_input` | `svc_storage`, `hal_input`, `hal_io`, `yjc_events` | `esp_event`, `esp_timer`, `nvs_flash` |
| `svc_model` | `svc_input`, `svc_storage`, `yjc_events`, `yuj-common` | `nvs_flash` |
| `svc_link` | `svc_input`, `svc_model`, `svc_power`, `hal_radio`, `yuj-common`, `yjc_events` | `esp_timer` |
| `svc_power` | `hal_power`, `hal_io`, `svc_storage`, `yjc_events`, `esp_timer` | `esp_event`, `nvs_flash` |
| `svc_feedback` | `hal_motor`, `hal_audio`, `yjc_events` | `esp_event`, `esp_timer` |
| `svc_led` | `hal_led`, `svc_power`, `svc_link`, `svc_input`, `svc_storage`, `yjc_events` | `nvs_flash`, `esp_timer` |
| `svc_storage` | `yuj-common` | `nvs_flash` |
| `svc_diag` | `hal_input`, `hal_io`, `hal_radio`, `svc_storage` | `nvs_flash` |
| `app_ui` | `svc_input`, `svc_link`, `svc_model`, `svc_power`, `svc_feedback`, `svc_led`, `svc_storage`, `svc_diag`, `hal_display`, `hal_io`, `yjc_events` | `lvgl`, `esp_lvgl_port`, `esp_app_format`, `esp_hw_support`, `nvs_flash` |

约定：每组件 `include/`（公共头，进 `INCLUDE_DIRS`）+ `src/`（私有，不进）→ **跨模块引私有头直接编译失败**。

### 2.4 组件依赖图

![组件依赖图](component-deps.drawio.png)

- 只画 `REQUIRES`（实线，构建期强制）；`PRIV_REQUIRES`（`esp_lcd` / `nvs_flash` / `esp_lvgl_port` 等）见 §2.3 表，图中不画线以免交叉。
- `main` 按 IDF 规则自动 requires 全部组件，图中只画到 `app_ui`；`app_ui` 对服务层的 8 条 `REQUIRES` 合并为一条标注（明细见 §2.3 表）。
- 依赖单向：`app_* → svc_* → hal_* → board`；服务层内部亦单向 `svc_link → svc_input → svc_model → svc_storage`，**无环**；`yuj-common` 只被 `svc_*` 引用。
- 图片内嵌 draw.io 源（`.drawio.png`），可用 draw.io 或 VS Code Draw.io 插件重新编辑。

**已定接口**：

| 关系 | 定案 | 理由 |
|---|---|---|
| `app_ui` 刷屏 | **直连 `hal_display`**，不建 `svc_display` | 屏是 LVGL 的 sink，无域逻辑 |
| `app_ui` 输入事件 | **统一走 `svc_input`**，UI 不直连 `hal_input` | 去抖/解码/映射只有一份 |
| `app_ui` 背光 | **直连 `hal_io`（例外）** | 背光是纯 UI 开关（TCA2 P1_0），无域逻辑；`hal_display` 不依赖 `hal_io` |

> 硬件检查/交互测试/校准统一收口到 `svc_diag` + `app_ui` 的「设备检测&校准」页；原独立 `main/selftest.c` 与 `CONFIG_YJC_SELFTEST` 已删除。串口兜底命令见 [cli.md](cli.md)。

## 3. 构建与 yuj-common 接线

顶层：

```cmake
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(yuj-core VERSION 0.1.0)     # 模块版本独立演进（law §4）
```

`components/yuj-common/CMakeLists.txt`（shim，不复制源码，铁律⑤）：

```cmake
set(COMMON_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../yuj-common")
idf_component_register(
    SRCS "${COMMON_DIR}/src/"            # 空目录时 SRCS 置空
    INCLUDE_DIRS "${COMMON_DIR}/include")
```

`yuj-common/CMakeLists.txt` 自身做成双端通吃：

```cmake
if(ESP_PLATFORM)
    idf_component_register(SRCS src/... INCLUDE_DIRS include)   # core 经 shim 引用
else()
    add_library(yuj-common STATIC src/...)                       # rx / Host 单测
    target_include_directories(yuj-common PUBLIC include)
endif()
```

**协议版本双端断言**（铁律②）：common 定义 `YJ_PROTOCOL_VERSION`；core 在 `svc_link` 内：

```c
#define YJC_EXPECTED_PROTOCOL_VERSION 2
_Static_assert(YJ_PROTOCOL_VERSION == YJC_EXPECTED_PROTOCOL_VERSION,
               "yuj-common 协议版本已变更：双端同改后再 bump 本值");
```

## 4. 配置基线

### 4.1 `sdkconfig.defaults`

| 键 | 值 | 理由 |
|---|---|---|
| `CONFIG_IDF_TARGET` | `esp32s3` | 锁定目标 |
| `CONFIG_ESPTOOLPY_FLASHSIZE` | `16MB` | N16R8 |
| `CONFIG_SPIRAM` / `MODE_OCT` | `y` | 8MB OPI PSRAM |
| `CONFIG_FREERTOS_HZ` | `1000` | 4ms 链路节拍需 1ms 粒度 |
| `CONFIG_PARTITION_TABLE_CUSTOM` | `partitions.csv` | 见 4.2 |
| `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG` | `y` | 板载原生 USB，无串口芯片 |
| `CONFIG_LOG_DEFAULT_LEVEL` | `INFO` | 实时路径代码内禁打印（core law §2） |
| `-Werror` | 顶层 `idf_build_set_property(COMPILE_OPTIONS "-Werror" APPEND)` | law §1.1 |

### 4.2 `partitions.csv`

```text
# Name,     Type, SubType,  Offset, Size,  Flags
nvs,        data, nvs,      ,       96K,
otadata,    data, ota,      ,       8K,
phy_init,   data, phy,      ,       4K,
ota_0,      app,  ota_0,    ,       3M,
ota_1,      app,  ota_1,    ,       3M,
assets,     data, spiffs,   ,       9M,          # LittleFS 挂 data/spiffs 子类型
coredump,   data, coredump, ,       64K,
```

合计 ≈15.2MB < 16MB ✅；与 [architecture §3.1](../../docs/architecture.md) 一致。

## 5. 运行时骨架

启动顺序、FreeRTOS 任务拆分与优先级见 [system-design.md](system-design.md) §1。

## 6. HAL 契约

| 头文件 | 职责 | 状态 |
|---|---|---|
| `hal_radio.h` | nRF24 收发/信道/IRQ 回调 | 总线 + STATUS/CONFIG 自检；收发待 `svc_link` |
| `hal_display.h` | esp_lcd ST7789（240×320） | 已实现：整屏填充/彩条（LVGL 归 `app_ui`） |
| `hal_input.h` | ADS7828 采样（I2C0） | 已实现：8 通道原始码 |
| `hal_io.h` | TCA9555 ×2 + 直连按键 + 背光 | 已实现 |
| `hal_audio.h` | MAX98357A（I2S） | 已实现：单频正弦音、音序播放、重复脉冲串 |
| `hal_led.h` | WS2812B（RMT） | 已实现：设色 |
| `hal_motor.h` | 马达 PWM（LEDC） | 已实现：占空比、死区映射、脉冲串 |
| `hal_power.h` | 电池 ADC（GPIO1） | 已实现：原始码/电压（未校准） |
| `hal_imu.h` | MPU6050 | 阶段二三，不建 |

规则：上层只 include `hal_<域>.h`；HAL 只 include `board.h`；驱动头一律 `PRIV_REQUIRES`（不穿透）。

## 7. 质量线

| 项 | 做法 |
|---|---|
| 格式化 | 仓库根补 `.clang-format`（C11 基线），提交前格式化 |
| Host 单测 | `yuj-common` 用 plain CMake + CTest，**不依赖 IDF**（CI 直接跑） |
| 模块单测 | IDF 按组件 `test/`；替身注入点在 HAL 边界 |
| CI | 动 `yuj-common` → core + rx 双端构建（law §3.2） |
