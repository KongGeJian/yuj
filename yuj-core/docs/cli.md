# 串口调试 CLI - cli.md

> **定位**：最小兜底观测/排查手段——LCD 能点亮时优先用「系统设置 → 设备检测&校准」；仅当启动异常或屏幕无法点亮时，用串口 CLI 确认启动链与点屏能力。
> **实现**：在 `main/cli.h`、`main/cli.c`。
> **与 DEBUG 页分工**：CLI 是连接主机后的按需命令查询；DEBUG 页是设备端 ESP_LOG 滚动窗口（默认关闭），适合无 PC 现场排障。
> **日志策略**：启动不刷周期性遥测，只保留启动链、错误与状态变化日志；实时值改由 CLI / UI 按需查看。

## 1. 使用方式

> **通道**：原生 USB Serial/JTAG（`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`），与日志同一串口。

- 打开：`idf.py -p /dev/cu.usbmodem* monitor`；
- 出现 `yjc>` 提示符后直接输入命令回车，`Ctrl+]` 退出。

## 2. 命令一览

| 命令 | 作用 |
|---|---|
| `help` | 显示命令列表 |
| `status` | 启动摘要 |
| `i2c` | I2C 地址 ACK 探测 |
| `disp fill <rrggbb>` | 整屏填充颜色（仅 UI 未启动时） |
| `disp bars` | 8 色竖条（仅 UI 未启动时） |
| `disp bl on\|off` | 背光开关 |
| `input` | 输入快照 |
| `reboot` | 软件复位 |

## 3. 命令详解

### 3.1 `help`

打印命令列表及简短用法。

### 3.2 `status`

打印启动摘要：固件版本、构建时间、IDF 版本、芯片信息、运行时间、输入健康、UI 状态、链路摘要。

### 3.3 `i2c`

I2C 地址 ACK 探测（只读）：

- I2C0：`0x48` ADS7828 / `0x68` MPU6050；
- I2C1：`0x20` TCA9555 #1 / `0x21` TCA9555 #2。

### 3.4 `disp`

- `disp fill <rrggbb>`：整屏填充指定颜色；
- `disp bars`：8 色竖条；
- `disp bl on|off`：背光开关（走 TCA9555 #2 P1_0，可确认背光通路）。

`disp fill/bars` 绕过 LVGL 直接调用显示 HAL，**仅 UI/LVGL 未启动时可用**；若 `yjc_ui_init()` 成功，CLI 标记 UI ready 并拒绝该命令，请改用设备检测页的显示屏测试。

### 3.5 `input`

打印输入快照：轴/旋钮/拨杆/按键位图（归一化值）。

### 3.6 `reboot`

立即软件复位；不等同于恢复出厂（清除配置请用 系统设置 → 恢复出厂）。

## 4. 安全约束

- `disp fill/bars` 与 UI 互斥：只在 UI 未接管面板时允许，避免与 LVGL 抢面板；
- CLI 与 UI/服务并发访问外设时复用现有 HAL 驱动锁；
- `i2c`、`input` 为只读探测，不修改业务配置。
