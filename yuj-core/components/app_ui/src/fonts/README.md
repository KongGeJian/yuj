# UI 字体

- 来源：macOS `Arial Unicode.ttf`（系统字体）子集，仅本项目 UI 用字，非商用分发
- 生成：`lv_font_conv --size 14/20 --bpp 4 --range 0x20-0x7E --symbols <UI 用字>`
- 用字变更后重新生成 `lv_font_yj_14.c` / `lv_font_yj_20.c`；新增文案务必同步 symbols
