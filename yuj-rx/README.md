# 接收机固件（STM32F103C8T6）

yuj 项目的接收机：2.4GHz nRF24 TDMA 从站，4ms 应答拍、8 路 PWM 输出、failsafe 执行。原型阶段用 Blue Pill + E01 面包板验证链路。

| 关联文档 | 内容 |
|---|---|
| [docs/getting-started.md](docs/getting-started.md) | 环境安装、构建、烧录、串口命令 |
| [docs/prototype-wiring.md](docs/prototype-wiring.md) | Blue Pill + E01 接线表（单一真源） |
| [docs/project-skeleton.md](docs/project-skeleton.md) | 工程结构、构建原理、质量线、里程碑 |
| [docs/system-design.md](docs/system-design.md) | 固件详设（运行时/时序/模块/failsafe/flash） |
| [docs/ai-coding/law.md](docs/ai-coding/law.md) | 模块规范增补（裸机/中断/PWM/flash） |
| [../docs/protocol.md](../docs/protocol.md) | 链路协议契约（双端共同） |
| [../docs/pcb.md](../docs/pcb.md) | 接收机硬件详设（§3） |

状态：P2 骨架（构建/PWM/nRF24 自检）完成；链路从机 P3 起。

## 快速开始

以下命令在**仓库根目录**执行：

```bash
cd yuj-rx
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=arm-none-eabi.cmake
cmake --build build
st-flash write build/yuj-rx.bin 0x08000000
st-flash reset
ls /dev/cu.usbserial* 2>/dev/null || echo "no device"   # 先确认设备名（可能列出多个）
screen /dev/cu.usbserial-XXXX 115200   # 退出：Ctrl-A 然后 K
```

串口命令（115200 8N1）：

| 命令 | 作用 |
|---|---|
| `stat` | 打印 uptime（`rx alive, ms=...`） |
| `pwm <1-8> <us>` | 单路脉宽（µs 越界钳位 1000–2000）；通道非法打印 usage |
| `pwm all <us>` | 8 路统一设置 |
| `radio` | nRF24 STATUS/CONFIG/RF_CH 自检 |

> 环境安装、接线与排障见 [docs/getting-started.md](docs/getting-started.md)。
