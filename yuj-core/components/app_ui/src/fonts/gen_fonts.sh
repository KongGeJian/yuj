#!/usr/bin/env bash
# 重新生成 UI 中文字体子集。
# 用法：在仓库根目录执行 yuj-core/components/app_ui/src/fonts/gen_fonts.sh
# 新增中文文案：把新汉字追加到同目录 ui_chars.txt（无分隔），再运行本脚本。
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
FONT_PATH="${YJ_UI_FONT:-/System/Library/Fonts/Supplemental/Arial Unicode.ttf}"
SYMBOLS="$(tr -d '\n' < "$HERE/ui_chars.txt")"

for SIZE in 14 16 20; do
    npx --yes lv_font_conv \
        --font "$FONT_PATH" \
        --range "0x20-0x7E" \
        --symbols "$SYMBOLS" \
        --size "$SIZE" \
        --bpp 4 \
        --format lvgl \
        --lv-include lvgl.h \
        --lv-font-name "yj_font_${SIZE}" \
        -o "$HERE/lv_font_yj_${SIZE}.c"
done
echo "fonts regenerated: lv_font_yj_14.c / lv_font_yj_16.c / lv_font_yj_20.c"
