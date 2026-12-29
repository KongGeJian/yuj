# 协议版本记录 - version-log.md

> 协议版本 `YJ_PROTOCOL_VERSION` 独立于模块版本；每次 bump 在本文档顶部追加一条记录。
> 版本纪律见 [law.md](ai-coding/law.md)

## v3 2026-12-29 绑定三次握手

- `YJ_PROTOCOL_VERSION` 升至 3，双端构建期断言一致。
- `BIND` 帧启用偏移 10–13 为 `txid`（uint32 小端），新增 `msg=3 CONFIRM`（ACK）；剩余偏移 14–18 仍补 0。
- 绑定流程：REQUEST → ACCEPT → CONFIRM；rx 收 CONFIRM 才写 Flash/应用新配置，core 收到匹配 ACCEPT 后保存 NVS 并重发 CONFIRM。

## v2 2026-12-10 新增 CFG 与 BIND 帧

- `YJ_PROTOCOL_VERSION` 升至 2，双端构建期断言一致。
- 新增 19B 帧：`CFG`（0x3，failsafe 预设 12×11bit µs 值）与 `BIND`（0x4，绑定请求/应答，携带 5B 地址并补零）。
- v1 的控制帧（0x1）与心跳帧（0x2）帧格式保持不变。

## v1 2026-11-20 初始协议

- 定义控制帧（0x1，12ch×11bit + 2B 帧头）与心跳遥测帧（0x2，5B：电压/上行 LQ/hop echo）。
- 建立 4ms TDMA 节拍、FHSS 纯函数跳频与双向 LQ 口径。
