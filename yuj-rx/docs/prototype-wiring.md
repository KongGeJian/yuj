# 接收机原型接线（Blue Pill + E01）

> 单一真源：本表。引脚以 `yuj-rx/src/*.c` 为准；改接线先改代码再改本表。

| Blue Pill | 外设 | 说明 |
|---|---|---|
| PA9 / PA10 | USB-TTL RX / TX | 调试串口 USART1，115200 8N1 |
| PA13 / PA14 | ST-Link SWDIO / SWCLK | 烧录与调试 |
| PA5 / PA6 / PA7 | E01 SCK / MISO / MOSI | SPI1，72MHz/8 = 9MHz |
| PA4 | E01 CSN | 软件片选，低有效 |
| PB0 | E01 CE | 收发使能 |
| PB1 | E01 IRQ | 上拉输入（P2 未用） |
| 3V3 / GND | E01 VCC / GND | **E01 仅 3.3V** |
| PA0–PA3 | PWM CH1–CH4（TIM2） | 50Hz，1000–2000µs |
| PB6–PB9 | PWM CH5–CH8（TIM4） | 同上 |
| PC13 | 板载 LED | 心跳，低有效 |

上电顺序：先接 GND → 3V3 → 信号线；E01 天线远离金属。
