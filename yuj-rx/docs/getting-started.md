# 快速上手 - getting-started.md

> 目标：从零复现 yuj-rx 原型（Blue Pill + E01），跑通构建、烧录与串口命令。
> 适用范围：**macOS**（Windows / Linux 命令按官方文档调整）。
> 接线单一真源：[prototype-wiring.md](prototype-wiring.md)；工程结构见 [project-skeleton.md](project-skeleton.md)。

## 1. 硬件准备

| 器件 | 数量 | 说明 |
|---|---|---|
| Blue Pill（STM32F103C8T6） | 1 | 原型主控 |
| E01-ML01DP5（nRF24L01+ PA/LNA） | 1 | **只接 3.3V**，接 5V 即损坏 |
| ST-Link | 1 | SWD 烧录与调试 |
| USB-TTL（3.3V 电平） | 1 | CH340 / CP2102 均可 |
| 面包板 + 杜邦线 | — | — |

> **上电输出**：INIT 状态 8 路不输出（P5 已实现，见 [system-design.md](system-design.md) §5），收到首个有效控制帧后才放行；调试时用 `pwm` 命令会直接改 CCR，上电前**勿接电调/舵机**，或先确认脉宽。

## 2. 安装工具链

```sh
brew tap osx-cross/arm
brew install osx-cross/arm/arm-gcc-bin@13 stlink
export PATH=/opt/homebrew/opt/arm-gcc-bin@13/bin:$PATH
```

| 组件 | 版本要求 | 说明 |
|---|---|---|
| Arm GNU Toolchain | **≥ 13.2，必须带 newlib** | `arm-gcc-bin@13`；固件使用 `nano.specs` / `nosys.specs` |
| st-flash | **≥ 1.7** | 随 `stlink` 安装 |
| CMake | ≥ 3.20 | 系统或 Homebrew 安装 |

验证：`arm-none-eabi-gcc --version`、`st-flash --version`。

## 3. 接线

按 [prototype-wiring.md](prototype-wiring.md) 接线，本文不复述引脚表；**改接线先改代码再同步该表**。E01 仅 3.3V。

## 4. 构建

以下命令在**仓库根目录**执行：

```bash
cd yuj-rx
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=arm-none-eabi.cmake
cmake --build build
```

| 产物 | 用途 |
|---|---|
| `build/yuj-rx.elf` | 调试符号（gdb / `st-util`） |
| `build/yuj-rx.bin` | 裸二进制（**`st-flash` 默认用它**，地址由命令给） |
| `build/yuj-rx.hex` | Intel HEX，**地址已内嵌**；给 STM32CubeProgrammer / 产线烧录 |
| `build/yuj-rx.map` | 链接映射（体积/符号排查） |

## 5. 烧录

ST-Link 与 Blue Pill SWD 四线：3V3 / GND / SWDIO / SWCLK（对应 PA13/PA14）。

```bash
# 方式 A：bin + 显式地址（st-flash 默认）
st-flash write build/yuj-rx.bin 0x08000000
st-flash reset   # 烧录后复位运行

# 方式 B：hex（地址已内嵌，无需给 0x08000000）
st-flash --format ihex write build/yuj-rx.hex
st-flash reset
```

> 也可用 STM32CubeProgrammer 直接下载 `yuj-rx.hex` 或 `yuj-rx.elf`。

## 6. 运行与调试

USB-TTL 接 USART1，**115200 8N1**：

```bash
ls /dev/cu.usbserial* 2>/dev/null || echo "no device"   # 先确认设备名（可能列出多个）
screen /dev/cu.usbserial-XXXX 115200   # 退出：Ctrl-A 然后 K
```

上电打印 boot banner；运行中 PC13 每 1s 翻转（绑定/ failsafe 时加快），状态行每 2s 输出一次 `rx alive ...`。

| 命令 | 作用 | 要点 |
|---|---|---|
| `stat` | 打印 uptime（`rx alive, ms=...`） | 心跳/存活检查 |
| `pwm <1-8> <us>` | 单路脉宽（µs 越界钳位 1000–2000）；通道非法打印 usage | 回显实际值 |
| `pwm all <us>` | 8 路统一设置 | 同上 |
| `radio` | nRF24 自检 | 打印 STATUS / CONFIG / RF_CH |

## 7. 排障

| 现象 | 排查 |
|---|---|
| 串口无输出 | PA9/PA10 是否交叉（PA9 TX→TTL RXD，PA10 RX←TTL TXD）；波特率 115200 8N1；USB-TTL 是否 3.3V 电平 |
| `radio` 读到全 `0x00` / `0xFF` | E01 供电（**只接 3.3V**、共地）、SPI1 接线（PA5/PA6/PA7）、CSN(PA4)/CE(PB0)；正常应为复位默认值（STATUS=0x0E、CONFIG=0x08、RF_CH=0x02） |
| st-flash 找不到设备 | SWD 四线、目标板供电、重插 ST-Link；Linux 另需 udev 权限 |
