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
├── main/                # 入口组件：app_main.c（初始化顺序）+ cli.c（最小串口兜底 CLI）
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

### 设备检查与串口 CLI

- **LCD 正常**：`Menu → 系统设置 → 设备检查&校准`（设备列表 → 详情 → 检查/测试 或 校准向导），逐项查看外设状态、运行交互测试与校准（摇杆/旋钮、电池采样、MPU6050）。
- **启动异常 / LCD 不亮**：使用最小串口调试 CLI，命令与边界见 [串口调试 CLI](docs/cli.md)（`help` / `status` / `i2c` / `disp` / `input` / `reboot`）。
- **日志策略**：启动只保留启动链、错误与状态变化日志，不再周期性输出 1Hz 原始遥测；实时值在 UI 或 CLI 按需查看。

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

