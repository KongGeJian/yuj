# 接收机原型接线（Blue Pill + E01）

> 接线以本表为准；代码引脚配置须与本表一致，改接线先改代码再同步本表。
> 板卡原理图（Blue Pill 最小系统）：[STM32F103C8T6核心板原理图](../../docs/datasheet/STM32F103C8T6核心板原理图.pdf)。

| Blue Pill | 外设 | 说明 |
|---|---|---|
| PA9 / PA10 | USB-TTL RXD / TXD | PA9 TX→TTL RXD，PA10 RX←TTL TXD；USART1，115200 8N1 |
| PA13 / PA14 | ST-Link SWDIO / SWCLK | 烧录与调试 |
| PA5 / PA6 / PA7 | E01 SCK / MISO / MOSI | SPI1，72MHz/8 = 9MHz |
| PA4 | E01 CSN | 软件片选，低有效 |
| PB0 | E01 CE | 收发使能 |
| PB1 | E01 IRQ | 上拉输入（固件暂未使用 IRQ） |
| 3V3 / GND | E01 VCC / GND | **E01 仅 3.3V** |
| PA0–PA3 | PWM CH1–CH4（TIM2） | 50Hz，1000–2000µs |
| PB6–PB9 | PWM CH5–CH8（TIM4） | 同上 |
| PB11 | 绑定键（预留） | P5 起使用，按下接地（内部上拉） |
| PC13 | 板载 LED | 心跳，低有效 |

上电顺序：先接 GND → 3V3 → 信号线；E01 天线远离金属。
