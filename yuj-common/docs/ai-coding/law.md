# yuj-common 模块规范 - law.md

> [总规范](../../../docs/ai-coding/law.md)，这里只写本模块增补。

## 1. 协议实现纪律

| 规定 | 说明 |
|---|---|
| 零平台依赖 | 禁止 include `esp_*` / `stm32f1xx_*` / FreeRTOS 等平台头——保证桌面可编译单测 |
| 不反向依赖 | 不得 include core/rx 任何文件、不引用任何硬件资源 |
| 契约与实现边界 | 位级契约唯一真源是 [protocol.md](../../../docs/protocol.md) §2；C 类型/长度常量定义于 `include/yj_protocol.h`，编解码只在 `src/yj_frame.c` 实现，core/rx 引用，**禁止手抄偏移量或重复实现** |
| Host 单测必配 | 帧编解码/跳频序列/LQ 窗口/边界值（通道钳制等）必须有桌面单测，改协议先改测试，测试要通过 |
| 确定性 | 跳频序列由 (种子, 计数) 纯函数生成——**禁随机数、禁全局可变状态**，两端结果逐 bit 一致 |

## 2. 版本纪律

> 本节是协议版本 bump 纪律的**单一真源**；总规范 §4、[protocol.md](../../../docs/protocol.md)、[version-log.md](../version-log.md) 与 `include/yuj_version.h` 只引用本节。

| 规则 | 说明 |
|---|---|
| `YJ_PROTOCOL_VERSION` | 定义于 `include/yuj_version.h`；yuj-core / yuj-rx 各自 pin `EXPECTED_PROTOCOL_VERSION` 并 `_Static_assert`，不一致编译失败 |
| 帧格式改动 | 必须双端同改 + bump；同一 PR 内更新 [docs/protocol.md](../../../docs/protocol.md) 并在 [version-log.md](../version-log.md) 顶部追加记录 |
| 只加不改的字段（预留位启用） | 允许 bump（兼容扩展）；仍须双端同改、更新契约并追加版本记录 |
| 与模块版本关系 | `YJ_PROTOCOL_VERSION` **独立演进，不随模块版本**；各模块版本遵循语义化 x.y.z（见总规范 §4） |
| CI | 动 `yuj-common/` 的 PR 必须 yuj-core + yuj-rx 双端构建通过 |
