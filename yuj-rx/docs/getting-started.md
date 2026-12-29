# 快速上手 - getting-started.md

> 目标：从零复现 yuj-rx 原型（Blue Pill + E01），跑通构建、烧录、调试与串口调试 CLI。
> 适用范围：**macOS 与 Windows 10/11 同一套方案**——VS Code（前端）+ 命令行工具链 + ST-Link；两平台命令与 VS Code 配置完全一致，仅安装方式不同。
> STM32F103 官方文档：https://www.st.com.cn/zh/microcontrollers-microprocessors/stm32f103.html

## 1. 方案总览

```text
VS Code（CMake Tools / Cortex-Debug / Serial Monitor）
   └─ CMake + Ninja  ──▶  arm-none-eabi-gcc + newlib  ──▶  yuj-rx.elf/.bin/.hex
                                   ├─ ST-LINK GDB Server（调试）
                                   └─ STM32_Programmer_CLI（烧录）
```

| 角色 | 工具 | Windows 10/11 | macOS |
|---|---|---|---|
| 编辑/调试前端 | VS Code + 扩展 | 同 | 同 |
| 编译器 + 构建 | arm-none-eabi-gcc（带 newlib）、CMake ≥3.22、Ninja | **STM32CubeCLT** 一次装齐 | **STM32CubeCLT**（GCC/Programmer/GDB）+ brew `cmake ninja` |
| 烧录 / 调试服务 | `STM32_Programmer_CLI`、`ST-LINK_gdbserver` | STM32CubeCLT 内含 | 同（CubeCLT 内含；或单独装 CubeProgrammer GUI版） |
| 配置生成（按需） | STM32CubeMX（维护 `.ioc`，不参与构建） | 同 | 同 |
| 串口 | VS Code Serial Monitor（备选见 §7） | 同 | 同 |
| USB 驱动 | ST-Link、CH340/CP2102 | 需要安装 | 免驱 |

> **yuj-rx 工具选型**：VS Code + **STM32CubeCLT**（构建/烧录/调试服务）+ **STM32CubeMX（可选，仅维护 `.ioc`）**；CMake 与 yuj-core 共用。
> 两平台都安装 STM32CubeCLT（官方支持 Windows / Linux / macOS 64-bit），一次获得 GNU 工具链、GDB、Programmer 与 SVD。macOS 也可沿用等价的 brew 组合（见 §3.2 方案 B）。两平台的构建、烧录命令与 VS Code 配置**逐字相同**。

VS Code 扩展（两平台一致）：

| 扩展 | 用途 |
|---|---|
| `ms-vscode.cmake-tools` | 读取 `CMakePresets.json`、配置/构建 |
| `ms-vscode.cpptools` | 代码补全、跳转 |
| `marus25.cortex-debug` | ST-Link 断点调试 |
| `ms-vscode.vscode-serial-monitor` | 串口终端（或者独立串口app也可以） |

## 2. 硬件准备

| 器件 | 数量 | 说明 |
|---|---|---|
| Blue Pill（STM32F103C8T6） | 1 | 原型主控；BOOT0 跳线置 **0** |
| E01-ML01DP5（nRF24L01+ PA/LNA） | 1 | **只接 3.3V**，接 5V 即损坏 |
| ST-Link | 1 | SWD 烧录与调试；Windows 需装 ST-Link 驱动（随 CubeCLT/CubeProgrammer） |
| USB-TTL（3.3V 电平） | 1 | CH340 / CP2102；Windows 需对应驱动 |
| 面包板 + 杜邦线 | — | — |

> **上电输出**：INIT 状态 8 路不输出（P5 已实现，见 [system-design.md](system-design.md) §5），收到首个有效控制帧后才放行；调试时用 `pwm` 命令会直接改 CCR，上电前**勿接电调/舵机**，或先确认脉宽。

## 3. 安装工具链

### 3.1 Windows 10/11

1. 安装 **STM32CubeCLT**（ST 官网 Windows 版）。新版已含 CMake/Ninja；若安装目录没有，再单独安装（`winget install Kitware.CMake Ninja-build.Ninja`）。把以下目录加入系统 PATH（或使用安装包提供的环境命令行）：
   - `<CubeCLT 安装目录>\GNU-tools-for-STM32\bin`
   - `<CubeCLT 安装目录>\CMake\bin`
   - `<CubeCLT 安装目录>\Ninja\bin`
   - `<CubeCLT 安装目录>\STM32CubeProgrammer\bin`
   - `<CubeCLT 安装目录>\STLink-gdb-server\bin`
2. 安装 **VS Code** 与 §1 的 4 个扩展。
3. 安装 ST-Link / CH340 驱动（CubeProgrammer 安装时勾选 ST-Link 驱动）。

### 3.2 macOS

安装 **STM32CubeCLT**（ST 官网，官方支持 macOS 64-bit）。macOS 装到 **`/opt/ST/STM32CubeCLT_<版本>/`**（不是 `/Applications`），先用 `find` 定位再入 PATH：

```sh
find /opt/ST -maxdepth 5 -name "arm-none-eabi-gcc" 2>/dev/null
find /opt/ST -maxdepth 5 -name "STM32_Programmer_CLI" 2>/dev/null
find /opt/ST -maxdepth 5 -name "ST-LINK_gdbserver" 2>/dev/null
# 典型结果：/opt/ST/STM32CubeCLT_1.23.0/GNU-tools-for-STM32/bin/arm-none-eabi-gcc
# 把 GNU-tools-for-STM32/bin、CMake/bin、Ninja/bin、STM32CubeProgrammer/bin、
# STLink-gdb-server/bin 追加到 ~/.zshrc 的 PATH
```

> **构建/烧录工具来源**：GNU 工具链、`STM32_Programmer_CLI`、`ST-LINK_gdbserver` 全部来自 **CubeCLT**；
> `cmake`/`ninja` 用 **brew 版**（与 yuj-core/ESP-IDF 共用）。不再安装 brew 的 `arm-gcc-bin@13`/stlink。

> 想永久生效：macOS 追加到 `~/.zshrc`；Windows 用「系统属性 → 环境变量」。
> 不加载 shell 配置的脚本/CI 环境也必须具备同样的 PATH，否则 CMake 报 `is not a full path and was not found in the PATH`。

### 3.3 验证（两平台相同）

> PATH 组成：CubeCLT 的 `GNU-tools-for-STM32/bin`、`STM32CubeProgrammer/bin`、`STLink-gdb-server/bin` + brew 的 `cmake`/`ninja`；该组合已实测可构建。

```sh
arm-none-eabi-gcc --version   # ≥ 13.2，且带 newlib
cmake --version               # ≥ 3.22（CMakeLists/Presets 需要）
ninja --version
STM32_Programmer_CLI --version
```

### 3.4 CubeMX（仅配置期使用）

日常编译/烧录/调试不需要 CubeMX；仅**改接线/外设配置或新建工程**时使用。

- **分工**：CubeMX 负责 `Core/`（`main.c` + 每外设一对 `gpio.c/spi.c/usart.c/tim.c/iwdg.c` + `stm32f1xx_it.c`/`*_hal_msp.c`/`syscalls.c`/`sysmem.c`/`system_stm32f1xx.c`）与 `Drivers/`；**`App/` 全部手写**，不参与生成。
- `.ioc` 已入库为配置真源：改配置先改 `.ioc`，再重生成 `Core/`/`Drivers/`。
- 重生成后需恢复的差异（见 [project-skeleton §2](project-skeleton.md)）：
  1. 链接脚本 Flash **63K**（末页 1K 留 flashcfg）；
  2. `main.c` 的 `USER CODE` 槽接 `app_init()/app_loop()`；`stm32f1xx_it.c` 的 SysTick 槽接 `yjr_link_tick_1ms()`；
  3. 根 `CMakeLists.txt` 用户区：`App/` 源 + `App/Inc` + `yuj-common` + App 源 `-Wextra -Werror` + bin/hex 后处理。
- `Drivers/` 为 CubeMX 复制版（CMSIS 必要头 21 个；HAL 全量源码、仅 16 个模块参与编译）——新增外设只改 `cmake/stm32cubemx/CMakeLists.txt`，不必重拷 Drivers。

## 4. 接线

按 [prototype-wiring.md](prototype-wiring.md) 接线，本文不复述引脚表；**改接线先改代码再同步该表**。E01 仅 3.3V。

## 5. 构建

仓库已提供 `CMakePresets.json`（预设 `Debug`/`Release`，Ninja + `cmake/gcc-arm-none-eabi.cmake`），两平台同一命令：

```bash
cd yuj-rx
cmake --preset Debug          # 配置（等价于 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake）
cmake --build --preset Debug  # 构建；交付/体积敏感时用 --preset Release（-Os）
cmake --build --preset Debug --clean-first # 强制重新构建
```

> 若旧 `build/` 用其它 generator（如 Makefiles），先删除 `build/` 再配置。

| 产物 | 用途 |
|---|---|
| `build/Debug/yuj-rx.elf` | 调试符号（Cortex-Debug / gdb） |
| `build/Debug/yuj-rx.bin` | 裸二进制（烧录需显式地址） |
| `build/Debug/yuj-rx.hex` | Intel HEX，**地址已内嵌**；交付/产线首选 |
| `build/Debug/yuj-rx.map` | 链接映射（体积/符号排查） |

**VS Code 内构建**：打开 `yuj-rx/` 目录，CMake Tools 自动识别 `CMakePresets.json`，选预设 `Debug`（或 `Release`）后 Build。建议在工作区设置（`.vscode/settings.json`，不入库）加：

```json
{
  "cmake.useCMakePresets": "always",
  "cmake.configureOnOpen": true
}
```

## 6. 烧录

SWD 四线：3.3V / GND / SWDIO（PA13）/ SWCLK（PA14），BOOT0=0，目标板供电。两平台同一命令：

```bash
# 推荐：hex（地址内嵌，无需给 0x08000000）
STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.hex -rst

# 或：bin（需显式地址）
STM32_Programmer_CLI -c port=SWD -w build/Debug/yuj-rx.bin 0x08000000 -rst
```

> GUI 不安装：统一用 CubeCLT 自带的 `STM32_Programmer_CLI` / `ST-LINK_gdbserver`。

## 7. 运行与串口

USB-TTL 接 USART1，**115200 8N1**（Blue Pill 自带 USB 口不连 USART1，必须用 USB-TTL）。

- **VS Code**：Serial Monitor 扩展 → 选端口（macOS `/dev/cu.usbserial-*`，Windows `COMx`）→ 115200；用**终端模式**输入并回车（发送消息模式默认不带换行符，需开启附加换行，否则命令不会执行）。
- 终端备选：macOS `screen /dev/cu.usbserial-XXXX 115200`（退出 Ctrl-A 再 K）；Windows 用 PuTTY/Tera Term 打开 `COMx`。

上电打印 boot banner；运行中 PC13 每 1s 翻转（2s 周期；failsafe 250ms、绑定 125ms），不做默认周期打印，观测用 `status` / `link` 命令（持续监视用 `link watch`，Ctrl+X 退出）。

完整命令清单、`link` 判读与台架门控说明见 **[cli.md](cli.md)**。

## 8. 调试（可选）

Cortex-Debug + ST-LINK GDB Server（CubeCLT / CubeProgrammer 自带）。在 `yuj-rx/.vscode/launch.json`（不入库）加：

```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Debug yuj-rx (ST-Link)",
      "type": "cortex-debug",
      "request": "launch",
      "servertype": "stlink",
      "serverpath": "/opt/ST/STM32CubeCLT_1.23.0/STLink-gdb-server/bin/ST-LINK_gdbserver",
      "stm32cubeprogrammer": "/opt/ST/STM32CubeCLT_1.23.0/STM32CubeProgrammer/bin",
      "device": "STM32F103C8",
      "interface": "swd",
      "executable": "${workspaceFolder}/build/Debug/yuj-rx.elf",
      "runToEntryPoint": "main",
      "cwd": "${workspaceFolder}"
    }
  ]
}
```

> cortex-debug 的 `servertype: "stlink"` 不会从 PATH 中查找 `ST-LINK_gdbserver`，所以要在 launch.json 中设置 `serverpath`（旧名 `stlinkPath`）和 `stm32cubeprogrammer`。

## 9. 排障

| 现象 | 排查 |
|---|---|
| CMake 报 `is not a full path and was not found in the PATH` | `arm-none-eabi-gcc` 不在 PATH：Windows 检查 CubeCLT 各 bin 是否入 PATH；macOS 检查 §3.2 的 `export`（脚本环境不读 `~/.zshrc`） |
| `ninja: command not found` | Windows 把 CubeCLT 的 `Ninja\bin` 加入 PATH；macOS `brew install ninja` |
| `STM32_Programmer_CLI` 找不到 | 把 CubeCLT/Programmer 的 `bin` 加入 PATH，或用全路径调用 |
| ST-Link 连接失败 | SWD 四线、目标板供电、BOOT0=0；Windows 装 ST-Link 驱动、换 USB 口/线；macOS 看系统报告是否枚举到 ST-Link |
| 串口无输出 | PA9/PA10 是否交叉（PA9 TX→TTL RXD，PA10 RX←TTL TXD）；115200 8N1；USB-TTL 是否 3.3V 电平；Windows 确认 COM 口号与驱动 |
| 能看输出但输入无响应/丢字符 | 先发 `status` 看是否返回（有返回=MCU 活着）；固件 RX 已改为中断+128B 环形缓冲（v2026-12-16 后）；仍无输入则查 USB-TTL RX 线、换终端/重插 USB-TTL（TX↔RX 短接回环自测） |
| `radio` 读到全 `0x00` / `0xFF` | E01 供电（**只接 3.3V**、共地）、SPI1 接线（PA5/PA6/PA7）、CSN(PA4)/CE(PB0)；正常应为 STATUS=0x0E、CONFIG=0x0F（PRX）、RF_CH 在 2–121（链路已初始化，非复位默认） |

## 10. 使用 DAP-Link

上面选的是ST-Link，如果使用串口调试就要多接一个USB-TTL模块，并多占用一个主机USB接口。

使用 DAP-Link 一个模块，可以实现 SWD下载+串口

DAP-Link 免驱，整体步骤和上面一致，这里说一下差异。

### 接线

PA9-PA10 + SWD <==杜邦线==> DAP-Link模块 <==USB线==> PC主机 

注意：
- PC主机USB接口选择：有时用USB3.2或USB分线器，握手不相应，换USB2.0或其他接口

### 安装 OpenOCD & 配置

> https://github.com/xpack-dev-tools/openocd-xpack/releases

上面debug使用 STLink-gdb-server，DAP-Link 要用 OpenOCD

解压后，将包安装到某个位置。我是 `C:\Users\<name>\AppData\Roaming\xPacks\openocd\xpack-openocd-0.12.0-7\bin\openocd.exe`

将 `C:\Users\<name>\AppData\Roaming\xPacks\openocd\xpack-openocd-0.12.0-7\bin` 加入到换机变量

控制台验证：
```sh
> openocd --version
xPack Open On-Chip Debugger 0.12.0+dev-02228-ge5888bda3-dirty (2025-10-04-22:44)
Licensed under GNU GPL v2
For bug reports, read
        http://openocd.org/doc/doxygen/bugs.html
```

### 调试

launch.json 配置
```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Debug yuj-rx (DAP-Link)",
      "type": "cortex-debug",
      "request": "launch",
      "servertype": "openocd",
      "device": "STM32F103C8",
      "interface": "swd",
      "executable": "${workspaceFolder}/build/Debug/yuj-rx.elf",
      "configFiles": [
        "interface/cmsis-dap.cfg",
        "target/stm32f1x.cfg"
      ],
      "searchDir": [],
      "runToEntryPoint": "main",
      "cwd": "${workspaceFolder}"
    }
  ]
}
```

注意：
- serverpath：这个不用配置，因为已经加入到环境变量了
- stm32cubeprogrammer：不用配置，因为这个只支持ST-Link

### 烧录

```bash
# 推荐：hex（地址内嵌，无需给 0x08000000）
openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg -c "program build/Debug/yuj-rx.hex verify reset exit"

# 或：bin（需显式地址）
openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg -c "program build/Debug/yuj-rx.bin 0x08000000 verify reset exit"
```

