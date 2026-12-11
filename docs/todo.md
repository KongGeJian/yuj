# 待办事项 - todo.md

> 执行台账。需求：[prd/](prd/)；生命周期规范：[ai-coding/law.md](ai-coding/law.md) §5.4

## 1. 待办项

### 1.1. 开发前置

- [ ] **链路原型验证**：yuj-core 不搭面包板，按 datasheet 直投 PCB（打样前做好校验/核算/审查）；yuj-rx 用 F103 最小系统板 + E01 面包板联动验证；core 侧验收口径 = **250Hz 稳定 + failsafe 可靠**（PRD-stage-1 §4）。**core 服务层/UI/硬件自检与 core↔rx 链路 P2–P5 均已实现（2026-12-11），待 joint 双板实测 250Hz/心跳/failsafe/绑定（PRD 验收 #2/#3）**（步骤见 [link-test.md](../yuj-rx/docs/link-test.md)）
- [ ] ESP-IDF / arm-none-eabi 工具链环境搭建验证
- [ ] **yuj-rx `.ioc` 生成**（触发条件：安装 STM32CubeMX）：按现有 `MX_*_Init` 录入时钟/引脚/外设，生成后与手写初始化逐项比对，`.ioc` 入库为配置真源
- [ ] CI 双端构建流水线（动 yuj-common 必双端构建）

### 1.2. 硬件

- [ ] **实物到货/原型实测挂账**：统一见 §1.4「首件/固件验证」。

### 1.3. 软件

- [ ] **拨杆位/极性 EDA 核对（C1 遗留）**：svc_input 以 LEV1=P0_0/1 … LEV4=P0_6/7、A 位低=-1/B 位低=+1 为假设；上板前对照 live EDA 网表确认，2 档杆第二输入按实物定
- [ ] **马达死区实测（C1 遗留）**：hal_motor 死区暂定 35%（逻辑 1% 映射到物理 35%）；实测最低可靠启动占空比后回写
- [ ] 电池电压单点校准（分压 68K/15K + ADC 曲线校准，NVS 存修正系数）
- [ ] 音量服务：软件数字音量 + 按喇叭 1W 限幅（GAIN 由硬件跳线定最大档）
- [ ] svc_input 迁移（P4）：ADS7828 移出链路任务；现走 input_read_all_fast（1ms/事务、总预算 2ms、静默）；800ms 为旧 input_read_all 假设
- [ ] demo.c 去留：P3 起 app_main 不再调用，保留作 bring-up 工具，待 G 段整理

### 1.4. 首件/固件验证（首版硬件到货后）

> review 已关闭但必须在首件上验证的项；逐项打勾，结果回写 parts.md/pcb.md/system-design.md，完成一项按 todo 生命周期删除。
>
> **验收清单（统一入口，按作用域拆分）**：遥控端 [yuj-core/docs/acceptance-checklist.md](../yuj-core/docs/acceptance-checklist.md)；接收机 [yuj-rx/docs/acceptance-checklist.md](../yuj-rx/docs/acceptance-checklist.md)；双板联调 [acceptance-checklist.md](acceptance-checklist.md)。清单项与本台账同生命周期。
>
> **首板自检（self-test）电气连通性（2026-12-08，10/10 通过）**：NVS、TCA9555×2 + 14 键 + 4 拨杆 + View/Menu/BOOT、WS2812、ST7789 刷屏、MAX98357 提示音、马达 PWM、电池 ADC（≈8.0V）、ADS7828 8ch、MPU6050（WHO_AM_I=0x68，Z≈1g）、nRF24 SPI 寄存器；I2C0=ADS7828+MPU6050、I2C1=TCA9555×2 全部 ACK；**拔 USB 纯电池运行正常**。

- [ ] **充电状态/UI**：5V→1 个闪电；PD 9V/12V→2 个；充满/拔线→0；IP2326 LED 亮/灭/闪对应慢充/充满/故障；CHRG 空闲时 TCA P1_1 <3.6V
- [ ] **IP2326 LED 感知**：pin6 亮时高电平、Q7 AO3400 栅压/导通；TCA P1_2 低（慢充）/高（灭）；闪烁可被 1.5s 窗口识别
- [ ] **TCA 状态节点电压**：CHRG(P1_1)/IP LED(P1_2)/PG(P1_3) 任何状态 ≤3.3V；CHRG 高阻时 LED2 不微亮
- [ ] **ADS7828**：固件 `PD1=0/PD0=1`；REFIN=VDD=3.3V；CH0–5 全行程无削顶、比率测量（3.3V 变化读数不变）
- [ ] **电池 ADC**：6.0/7.2/8.4V 校准；6.4V 警告/6.1V 严重；BMS DB 实际过放点 4.5V 组；充电时电量显示稳定
- [ ] **IP2326 地/均衡**：U4-24=BAT_0V；正常充电 B−–P− 压差；模拟 OD 关断恢复；两节电压均衡
- [ ] **D4 马达续流**：Q5 漏极关断尖峰 <30V；1N5819 K→+5V/A→drain；马达无异响/复位
- [ ] **机械/物料**：SW3 G12/G060 柄高与通断；RP1/RP2 同封装；SW18–21 2/3 档；D4 直插高度
- [ ] **TP5100 快充 CC/CV 复测**：电池放到 7.6–7.8V 再插 9V，预期 Rs1 压差 ≈100mV、输入 ≈1.9A；充满记 CV 终点。未达标用 12V（CFG1=24k）对照或换片（2026-12-06 实测仅见 CV 尾段 0.35–0.4A、CV≈8.3V，CC 未观测到；VS–BAT 与 Rs1 压差一致，排除焊点串联电阻）
- [ ] **充电电流标定**：PD 9V/2A 头 → ~1.8A；5V/2A 头 → IP2326 ~1.0A
- [ ] **MAX98357**：GAIN 档位选择（R35/R36 选焊）+ 喇叭 1W 音量限幅

## 2. 延后优化项

- [ ] 霍尔摇杆升级（替代电位器，防磨损漂移；软件 ADC/校准全复用）
- [ ] 模拟扳机 L2/R2（ADS7828 CH6–7 已预留）
- [ ] ICM-42688-P 换装（引脚兼容，整模块焊接换装=重焊；spec 已写明性能差异）
- [ ] 射频模块升级 E01-2G4M27D（Radio HAL 只改参数表；封装兼容已核对）
- [ ] **yuj-rx 量产主控再评估**（阶段一沿用 F103C8 原型；候选 STM32F030/G030、CH32V203、STC32G）——**触发条件：链路原型 250Hz / failsafe 验证通过**

## 3. 搁置项

- [ ] **网页浏览（初步想法，2026-12-09 记录）**：网络信息页在 WiFi 下浏览网页；不成熟，形态/可行性未定。**触发条件：阶段三具体实现时重新规划**（届时入 PRD-stage-3）
- [ ] **接收机 LDO 选型搁置**（随接收机整机板）：口径 ≥300mA、压差 ≤0.4V；候选 ME6211C33/XC6204/RT9013，AMS1117 压差 1.1V 出局

## 4. 二/三阶段功能（需求届时入 PRD-stage-2/3）

- [ ] **均衡充电提醒**：PG 脚判定 5V/9V，NVS 记时间戳，超 30 天系统信息页提示「建议 5V 维护充」
- [ ] CDC 上位机协议设计（校准/配置/固件升级）
- [ ] 蓝牙手柄（BLE HID）
- [ ] 游戏大厅框架 + 首个游戏
- [ ] 图传子系统调研（独立模块 + 连接器形态）
- [ ] 天气/NTP（WiFi，与 nRF24 控制链路无冲突）
