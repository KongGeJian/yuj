# 遥控终端嵌入式软件（ESP32-S3）

ESP-IDF + CMake + LVGL。链路主站（TDMA 节拍发起方）、UI、模型管理、USB 双模式。

## 1. 环境清单

- ESP-IDF: v6.1.1
- LVGL: 9.6.0（esp_lvgl_port 2.9.3）
- 主控芯片： ESP32-S3（N16R8：16MB Flash / 8MB OPI PSRAM）

## 2. 项目架构 & 结构

> 详参：[工程骨架](docs/project-skeleton.md) §2（目录纪律、依赖表与依赖图）

```text
yuj-core/
├── docs/                # 文档库
├── main/                # 入口组件：app_main.c（初始化顺序）+ selftest.c（硬件自检）
├── components/          # 模块/组件（include/ 公共头，src/ 私有实现）
│   ├── app_*/           # 应用层。用户可见逻辑（界面、交互、模式切换）
│   ├── svc_*/           # 服务层(service)。有状态、跨模块的业务能力
│   ├── hal_*/           # 硬件抽象层(HAL)。单一外设访问，封装驱动细节
│   ├── board/           # 引脚表，唯一真源。引脚对照 hw/yuj-core 原理图
│   └── yuj-common/      # 链路协议公共库（外链到 ../yuj-common）
├── managed_components/  # 组件管理器自动生成，不手改
├── test_apps/           # 跨组件集成测试（规划中）
├── CMakeLists.txt       # 顶层构建：EXTRA_COMPONENT_DIRS=components
├── sdkconfig.defaults   # 配置基线（改这里，不改 sdkconfig）
├── partitions.csv       # 分区表。OTA×2 / NVS / assets / coredump
└── build/               # 【生成】编译产物
```

![组件依赖关系图](docs/component-deps.drawio.png)

## 3. 开发环境 & 运行

> 环境安装（macOS / EIM）见 [快速开始](docs/getting-started.md)，本节只列日常命令。

激活环境（每个新终端执行一次）：

```sh
source ~/.espressif/tools/activate_idf_v6.1.1.sh
idf.py --version    # 验证，应输出 ESP-IDF v6.1.1
```

常用命令（在 `yuj-core/` 目录下执行，强烈建议 VS Code 新起一个窗口定位到 yuj-core 目录）：
```sh
# 首次配置（选芯片，重建 sdkconfig）
idf.py set-target esp32s3

# 编译
idf.py build

# 烧录
idf.py -p /dev/cu.usbmodem* flash

# 监视日志（`Ctrl+]` 退出）
idf.py -p /dev/cu.usbmodem* monitor

# 烧录 + 监视一步到位
idf.py -p /dev/cu.usbmodem* flash monitor

# 清构建目录 / 清 Flash
idf.py fullclean
idf.py -p <PORT> erase-flash
idf.py -p <PORT> erase-otadata  # 只擦除 OTA 数据
```

> - 串口名见 `ls /dev/cu.*`（原生 USB 为 `cu.usbmodem*`）。
> - **改配置改 `sdkconfig.defaults`，不要只改 menuconfig**（`sdkconfig` 已 gitignore）。
> - 更多 `idf.py` 命令，参见：https://docs.espressif.com/projects/esp-idf/zh_CN/v6.1.1/esp32s3/api-guides/tools/idf-py.html

### 硬件自检模式（self-test）

用于新板首测或外设故障隔离。开启后固件**跳过服务/UI/链路**，逐项初始化并验证全部 HAL，
串口输出 `PASS/FAIL` 汇总，随后进入 1Hz 循环监控（输入/电源/充电状态）。

开启（二选一，测完记得关闭）：

```sh
# 方式 A：menuconfig 临时开启
idf.py menuconfig      # yuj-core → Self-test
# 方式 B：临时在 sdkconfig.defaults 追加
echo "CONFIG_YJC_SELFTEST=y" >> sdkconfig.defaults
```

编译烧录与正常固件相同：

```sh
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

预期输出：

```text
yuj-core self-test, build ... 
[ 1/10] NVS                    PASS
[ 2/10] TCA9555 x2             PASS  TCA1=0xFFFF TCA2=0xFFBF
[ 3/10] Direct keys            PASS  bits=0x00
[ 4/10] Charge status          PASS  P1=0x77
[ 5/10] WS2812                 PASS  R/G/B/W
[ 6/10] ST7789                 PASS  fill+color bars
[ 7/10] MAX98357A              PASS  melody
[ 8/10] Motor PWM              PASS  ramp 30/60%
[ 9/10] Battery ADC            PASS  7900-7950 mV
[10/10] ADS7828                PASS  CH0-7: 2048 ...
[11/10] MPU6050                PASS  WHO=0x68 XYZ=...
[12/10] nRF24 SPI              PASS  STATUS=0x0E CONFIG=0x08
SUMMARY: N pass, M fail
FAILED: ...
```

- 覆盖：NVS、TCA9555×2、直连键、充电状态、WS2812、ST7789（含背光）、MAX98357A、
  马达（死区补偿后 30/60%）、电池 ADC、ADS7828 8 通道、MPU6050、nRF24 SPI 自检
- 自检模式会驱动马达/喇叭/屏幕，请确认装配安全；测试完成后关闭 `CONFIG_YJC_SELFTEST`
  并重烧正式固件
- 自检结果可对照 [首件验收清单](docs/acceptance-checklist.md) 记录

### 代码格式化

仓库根 `.clang-format` 统一风格

> clang-format 21.1.3（IDF 自带 esp-clang）。激活 IDF 环境后，`clang-format` 已随 esp-clang 加入 PATH

```sh
clang-format -i main/*.c components/*/src/*.c components/*/include/*.h

# 只检查不改（提交前 / CI）
clang-format --dry-run --Werror main/*.c components/*/src/*.c components/*/include/*.h
```

> 未激活环境时，可用IDE自动的功能「格式化文档」

## 4. 系统详设

> 详参：[软件系统详设](docs/system-design.md)

