# 概览说明

## 库存已有的元件/模块

- 常用贴片电阻、电容 | 0805 封装
- 常用 NMOS、三极管 
- LED | 0805 封装
- 2.54mm 排针排母 若干

| 名称 | 数量 | 规格 | 链接 | 备注 |
| --- | --- | --- | --- | --- |
| 震动电机-1 | 1 | 3.3V 60mA 圆柱形状 φ12 L18.5 |  | AO3400A,N-MOS驱动 |
| 震动电机-2 | 1 | 3.3V 240mA 圆柱扁平形状 φ12 H10 L17 |  | AO3400A,N-MOS驱动 |
| E01-ML01DP5 | 1 | 直插型 |  |  |
| 拨动开关 | 1 | SK-22F03 G12 6脚2档卧式拨动 柄高12 | [淘宝](https://item.taobao.com/item.htm?id=577147417885&skuId=5962838872069) | 3A，双通道可以并联 |
| USB-3.1 type-c | 5 | 16P贴片,4脚直插 |  |  |
| RT9193-3.0 | 若干 | SOT23-5 |  |  |
| 轻触/微动开关 | 若干 | 贴片,6x6x7,4脚 |  | 多用于rst、boot功能 |
| 18650 | 2 | 3C10A容量3500mAh;12C20A容量2500mAh |  | 手里两种规则都有 |
| 功率电感 22uH | 若干 | 1040 一体成型 贴片 | [功率电感-一体式磁屏蔽](./功率电感-一体式磁屏蔽.pdf) |
| 15K电阻 | 若干 | 0805,1/8W,1% |  |  |

## 采购元件/模块

> 这里的数量是采购数量，真实用量按照实际电路图BOM定。采购数量>=BOM数量，个别富裕是备用。

### 已到货

| 名称 | 数量 | 规格 | 链接 | 备注 |
| --- | --- | --- | --- | --- |
| E01-ML01DP5 | 1 | 直插型 | [淘宝](https://detail.tmall.com/item.htm?id=597478521998&skuId=4330003247448) |  |
| 航模摇杆 | 2 | 小号万向（回中）轴承5k（带线） | [淘宝](https://item.taobao.com/item.htm?id=597437498079&skuId=4612601533170) |  |
| 18650电池盒 | 2 | SMD_18650-1S |  | 立创搜 BH-18650-B1BA002 |
| ESP32-S3-WROOM-1-N16R8 | 1 | Wi-Fi+蓝牙5.0 16MB 32位双核MCU模组 | [淘宝](https://item.taobao.com/item.htm?id=701482545996) |  |
| MPU-6050 | 1 | GY-521,模块 | [淘宝](https://item.taobao.com/item.htm?id=1050364010446&skuId=6246790314664) |  |
| 功能开关 6*5 | 10 | 无声开关,SMD,6x6x5mm | [淘宝](https://item.taobao.com/item.htm?id=718808066599)、[立创](https://item.szlcsc.com/140225.html?lcsc_vid=EVFYXwIFFFIKUlMHQFMMVgdWFlkPU1wEQ1kMXldfE1IxVlNfRFVbUFxXQVdbVDsOAxUeFF5JWBYZEEoEFggKEkoFGAxBCBAOEhNAFwwW) | 立创搜 K2-1817UQ-C4SW-01，用于左十字键和右XYAB |
| 摇臂拨杆开关 | 4 | 直插，3脚2档 2个，3脚3档 2个，红色 | [淘宝](https://item.taobao.com/item.htm?_u=nd0tp5f962d&id=608414253425&skuId=6288534874340)、[立创](https://item.szlcsc.com/1879284.html?lcsc_vid=EVFYXwIFFFIKUlMHQFMMVgdWFlkPU1wEQ1kMXldfE1IxVlNfRFVbUFxXQVdbVDsOAxUeFF5JWBYZEEoEFggKEkoFGAxBCBAOEhNAFwwW) | 立创搜 MT-0-103-A101-M200-RS |
| 肩键 轻触开关 | 4 | 带灯轻触按键6x6x9，插件，90度卧式 | [淘宝](https://item.taobao.com/item.htm?id=677075017698&skuId=5042641118703) | LED绿x2，LED蓝x2 |
| 电位旋钮 | 2 | RV0932立式,B103(10K),长柄 | [淘宝](https://item.taobao.com/item.htm?id=570909647142&skuId=5965079700718) | 配两个金色铝合金旋钮帽 |
| IO扩展 TCA9555PW | 2 | TSSOP-24,16位,I²C | [TCA9555PW](./TCA9555PW.pdf) [TCA9555-TI官方](./TCA9555-TI官方.pdf) |  |
| 模拟采样 ADC ADS7828 | 1 | TSSOP-16,12bit,8ch,I²C | [ADS7828](./ADS7828.pdf) |  |
| 摇杆线母座 | 10 | 1.25接插件连机器,6P,卧贴 |  | 链接摇杆 |
| 音频功放 | 1 | MAX98357模块,BGA封装 | [淘宝](https://item.taobao.com/item.htm?id=954709712228&skuId=5875868465203) |  |
| 扬声器 | 1 | 8Ω 1W,2030椭圆,厚3.5 | [淘宝](https://item.taobao.com/item.htm?id=626703811850&skuId=4437307504934) | 接音频功放模块 |
| 显示屏 LCD | 1 | TFT,2.4寸,IPS,分辨率240x320,SPI,裸屏 | [淘宝](https://item.taobao.com/item.htm?id=1059321314000&skuId=6102228288493) | 品牌：金逸晨，驱动：ST7789 |
| ESD保护器 USBLC6-2SC6 | 5 | SOT-23 | [USBLC6-2SC6](./USBLC6-2SC6.pdf) |  |
| MP1584EN降压模块 | 4 | 5.0V,黑板 2个;3.3V,黑板 2个 | [淘宝](https://detail.tmall.com/item.htm?id=844653892063&skuId=5922743088954) | 主板上直接焊接模块 | 
| BMS 2S锂电保护板 | 1 | 不带均衡，7.4V/8.4V,2串18650 | [淘宝](https://item.taobao.com/item.htm?id=988995955625&skuId=5958190217239) | 购买的是模块，模块占地方，将模块元件移植到主板上 |
| PD诱骗 CH224K | 1 | ESSOP-10 | [CH224](./CH224.pdf) |  |
| 锂电池充电器芯片 TP5100 | 1 | QFN-16,2A开关降压,8.4V | [TP5100](./TP5100.pdf) |  |
| 锂电池升压充电芯片 IP2326 | 1 | QFN-24,15W快充 | [IP2326](./IP2326.pdf) |  |
| 功率电感 2.2uH | 5 | 0630 一体成型 贴片 | [功率电感-一体式磁屏蔽](./功率电感-一体式磁屏蔽.pdf) |  |
| 采样电阻 0.05欧 | 10 | 1206贴片，0.05R ±1% 1/2W |  |  |
| FPC连接器0.5MM | 4 | 上接,12P |  |  |
| RGB LED | 2 | WS2812 |  |  |
| 1.25接插件2P | 10 | 1.25mm,2P,卧贴 |  | 接扬声器、震动马达 |
| 75K电阻 | 50 | 0805,1/8W,1% |  |  |
| 4.7R电阻 | 50 | 0805,1/8W |  |  |
| 120K电阻 | 50 | 0805,1/8W |  |  |
| 68K电阻 | 50 | 0805,1/8W |  |  |

## 板卡/参考资料

| 名称 | 文件 | 用途 |
| --- | --- | --- |
| STM32F103C8T6 核心板（Blue Pill）原理图 | [STM32F103C8T6核心板原理图.pdf](./STM32F103C8T6核心板原理图.pdf) | 接收机原型接线/引脚核对的板级依据 |
