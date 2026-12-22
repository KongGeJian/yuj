# yuj-common 模块规范 - law.md

> 只写本模块增补，总规范见 [../../../docs/ai-coding/law.md](../../../docs/ai-coding/law.md)。

## 1. 协议实现纪律

| 规定 | 说明 |
|---|---|
| 零平台依赖 | 禁止 include `esp_*` / `stm32f1xx_*` / FreeRTOS 等平台头——保证桌面可编译单测 |
| 不反向依赖 | 不得 include core/rx 任何文件、不引用任何硬件资源 |
| 帧格式唯一真源 | 字段/偏移量只在头文件定义一次（带注释），两端引用，**禁止手抄偏移量** |
| 版本 bump 纪律 | 帧格式改动 → bump `PROTOCOL_VERSION` + 双端同改 + 更新 `docs/protocol.md` + 在 [version-log.md](../version-log.md) 顶部追加记录，同一 PR |
| Host 单测必配 | 帧编解码/跳频序列/边界值（通道钳制等）必须有桌面单测，改协议先改测试 |
| 确定性 | 跳频序列由 (种子, 计数) 纯函数生成——**禁随机数、禁全局可变状态**，两端结果逐 bit 一致 |
