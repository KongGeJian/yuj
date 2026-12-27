# 遥控端验收清单 - d-checklist.md（yuj-core）

> 作用域：仅 yuj-core 独立功能。双向联调项见 [总清单](../../docs/acceptance-checklist.md)；接收机项见 [yuj-rx/docs/acceptance-checklist.md](../../yuj-rx/docs/acceptance-checklist.md)。
> 生命周期与 [todo.md](../../docs/todo.md) 一致：通过后回写说明文档，完成项按 todo 生命周期删除（2026-12-27：U-25 充电状态判定、U-26 快充抬压补偿、U-27 方向键长按加速通过，单端清单清零）。

## 0. 烧录与排查

> 硬件检测（怀疑某外设/新板）：优先用「系统设置 → 设备检测&校准」逐项检测/校准；屏幕无法点亮时用串口 CLI 兜底（`i2c` / `disp` / `input`，见 [cli.md](cli.md)）。

## 1. 记录规范

- 每项填写：通过/失败 + 现象 + 关键数值 + 时间
- 失败项回写对应文档（parts/pcb/system-design）并转 todo；通过项按生命周期删除并回写说明文档
