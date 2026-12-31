# 链路协议公共库（yuj-common）

两端固件（yuj-core / yuj-rx）共享的协议实现：帧编解码、FHSS 跳频、LQ 统计、链路常量与 `YJ_PROTOCOL_VERSION`。

> 协议契约单一真源：[docs/protocol.md](../docs/protocol.md)；
> 版本历史：[docs/version-log.md](docs/version-log.md)。

## 1. 模块边界

| 项 | 约定 |
|---|---|
| 形态 | 纯源码库（头文件 + 3 个 `.c`）；yuj-core 经 IDF component shim 构建，Host 单测/yuj-rx 作为普通 CMake 库构建，不单独发布产物 |
| 平台 | 零平台依赖（禁 `esp_*` / `stm32f1xx_*` / FreeRTOS）→ Host 可编译跑单测 |
| 依赖 | 单向 `yuj-common ← yuj-core / yuj-rx`，禁止反向 include |
| 版本 | `YJ_PROTOCOL_VERSION`（`include/yuj_version.h`），两端 pin 并构建期断言一致 |

## 2. 文件职责

```text
yuj-common/
├── docs/                   # 文档库
│   └── version-log.md      # 协议版本历史
├── include/
│   ├── yj_protocol.h       # 帧类型/字段/长度契约 + 编解码 API
│   ├── yj_fhss.h           # 120 信道跳频纯函数
│   ├── yj_lq.h             # 250 帧窗口 LQ 统计
│   ├── yj_link.h           # 链路地址/绑定信道/帧宽/默认种子等双端常量
│   └── yuj_version.h       # YJ_PROTOCOL_VERSION
├── src/
│   ├── yj_frame.c          # CTRL/HB/CFG/BIND 编解码与帧类型识别
│   ├── yj_fhss.c           # xorshift32 跳频实现
│   └── yj_lq.c             # LQ 窗口实现（实收/应收）
├── tests/
│   ├── CMakeLists.txt      # 单测目标注册
│   ├── test_frame.c        # 帧编解码/边界/黄金字节
│   ├── test_fhss.c         # 跳频范围/确定性/种子差异
│   └── test_lq.c           # LQ 窗口/取整
├── CMakeLists.txt          # Host/rx CMake 库与单测开关
└── README.md
```

## 3. 引用方式

- yuj-core：经 `yuj-core/components/yuj-common` shim 走 `idf_component_register()`；
- yuj-rx: 经 `yuj-rx/CMakeLists.txt` 通过 `add_subdirectory()` 走源码级相对路径引入；

禁止复制到下游工程；修改接口/常量只改本目录。

## 4. Host 单测

```sh
cd yuj-common
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```
