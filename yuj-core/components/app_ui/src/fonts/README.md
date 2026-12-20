# UI 字体

- 来源：macOS `Arial Unicode.ttf`（系统字体）子集，仅本项目 UI 用字，非商用分发
- **用字清单**：`ui_chars.txt`（唯一真源；含 ASCII 之外的汉字，无分隔追加）
- **生成脚本**：`gen_fonts.sh`（14/16/20 号、4bpp、LVGL 格式；16 号用于 NavBar 面包屑）
- 新增中文文案步骤：
  1. 把新汉字追加到 `ui_chars.txt`
  2. 运行 `yuj-core/components/app_ui/src/fonts/gen_fonts.sh`
  3. 重新编译（`lv_font_yj_14.c/16.c/20.c` 已在 CMake SRCS 中）
- 字体文件可用环境变量 `YJ_UI_FONT` 覆盖（默认 macOS Arial Unicode 路径）
- `lv_font_yj_*.c` 顶部 `Opts:` 是 `lv_font_conv` 自动写入的**生成命令注释**（含当时 `--symbols` 字符表），不参与编译/运行；字体是编译期位图，运行时不能直接读 `ui_chars.txt`。改字表后必须重跑 `gen_fonts.sh` 再编译。
