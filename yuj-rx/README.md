# 接收机固件（STM32F103C8T6）

CMake + arm-none-eabi-gcc 裸机固件。链路从站（TDMA 应答方）、8 通道 PWM 输出、双模供电。

| 关联文档 | 内容 |
|---|---|
| [../docs/pcb.md](../docs/pcb.md) | 接收机板硬件详设（§3）：双模电源、LED、输出接口 |
| [docs/ai-coding/law.md](docs/ai-coding/law.md) | 模块增补规范：裸机/中断/PWM/flash |
| [../docs/protocol.md](../docs/protocol.md) | 链路协议契约 |

状态：阶段一开发中。原型 Blue Pill + E01 模块（先于整机板验证链路）。

## 开发环境 & 运行

| 依赖 | 安装 |
|---|---|
| arm-none-eabi-gcc（含 newlib，≥13.2） | `brew tap osx-cross/arm && brew install osx-cross/arm/arm-gcc-bin@13 stlink`；`export PATH=/opt/homebrew/opt/arm-gcc-bin@13/bin:$PATH` |
| stlink（st-flash ≥1.7） | 随上一行同一 brew 命令安装 |
| USB-TTL | 任意 3.3V 电平串口模块（CH340/CP2102），115200 |

```bash
cd yuj-rx
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=arm-none-eabi.cmake
cmake --build build
st-flash write build/yuj-rx.bin 0x08000000
```

串口命令（115200 8N1）：

| 命令 | 作用 |
|---|---|
| `stat` | 运行状态 |
| `pwm <1-8> <us>` | 设置单路脉宽（1000–2000） |
| `pwm all <us>` | 8 路统一设置 |
| `radio` | nRF24 STATUS/CONFIG/RF_CH 自检 |