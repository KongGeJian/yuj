#!/usr/bin/env python3
"""icons -> LVGL C 数组（只做缩放 + 格式转换；抠底在 docs/icons 素材阶段完成）。

用法（仓库内任意目录）:
    python3 yuj-core/components/app_ui/src/assets/gen_icons.py

依赖: pip3 install pillow

源目录: yuj-core/docs/icons（唯一真源，保留母版）
规则（符号名按文件序号生成，代码按 id 直接取图，不维护映射表）:
    docs/icons/0.主菜单/N.xxx.png    -> ic_menu_N  96x96
    docs/icons/1.模型管理/N.xxx.png  -> ic_tpl_N   64x64 + 32x32
    docs/icons/logo.png              -> ic_logo    128x128
    docs/icons/{慢充,快充,故障}.png   -> ic_batt_{slow,fast,fault} 10x10
    docs/icons/5.系统设置/联系我们.png -> ic_about_qr 112x112
输出: 同目录 icons_gen.c / icons_gen.h（编译进固件，RGB565A8）

新增图标: 放入对应目录并保证序号连续，重跑本脚本，再把新符号加入 CMake 即可（CMake 无需改）。
"""

import os
import re
import sys

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("需要 Pillow: pip3 install pillow")

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
ICON_ROOT = os.path.join(CORE, "docs", "icons")

# (源目录相对 icons, 符号前缀, [(尺寸, 后缀), ...])
RULES = [
    ("0.主菜单", "ic_menu", [(96, "")]),
    ("1.模型管理", "ic_tpl", [(64, "_64"), (32, "_32")]),
]
LOGO = ("logo.png", "ic_logo", [(128, "")])

# 状态栏电池左侧符号（百分比槽位互斥显示，10x10 与电池体左侧对齐）
BATT_ICONS = [
    ("慢充.png", "ic_batt_slow", [(10, "")]),
    ("快充.png", "ic_batt_fast", [(10, "")]),
    ("故障.png", "ic_batt_fault", [(10, "")]),
]

# 关于页服务支持二维码（临时沿用 docs/icons/5.系统设置/联系我们.png）
ABOUT_ICONS = [
    ("5.系统设置/联系我们.png", "ic_about_qr", [(112, "")]),
]


def load_rgba(path):
    return Image.open(path).convert("RGBA")


def resize_premultiplied(im, size):
    """在预乘 alpha 空间缩放，避免透明边缘出现白/黑晕。"""
    px = im.load()
    w, h = im.size
    pre = Image.new("RGB", (w, h))
    alpha = Image.new("L", (w, h))
    pp, ap, pr = px, alpha.load(), pre.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = pp[x, y]
            ap[x, y] = a
            pr[x, y] = (r * a // 255, g * a // 255, b * a // 255)
    pre = pre.resize(size, Image.LANCZOS)
    alpha = alpha.resize(size, Image.LANCZOS)
    out = Image.new("RGBA", size)
    po, ao = pre.load(), alpha.load()
    oo = out.load()
    for y in range(size[1]):
        for x in range(size[0]):
            a = ao[x, y]
            if a == 0:
                oo[x, y] = (0, 0, 0, 0)
            else:
                r, g, b = po[x, y]
                oo[x, y] = (min(255, r * 255 // a), min(255, g * 255 // a), min(255, b * 255 // a), a)
    return out


def rgb565a8_bytes(im):
    """LVGL RGB565A8: 先 w*h*2 字节 RGB565（小端），再 w*h 字节 alpha。"""
    w, h = im.size
    data = bytearray()
    px = im.load()
    for y in range(h):
        for x in range(w):
            r, g, b, _ = px[x, y]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            data += bytes((v & 0xFF, (v >> 8) & 0xFF))
    for y in range(h):
        for x in range(w):
            data.append(px[x, y][3])
    return bytes(data)


def emit_array(name, data):
    lines = []
    lines.append("static const\nLV_ATTRIBUTE_MEM_ALIGN uint8_t %s_map[] = {" % name)
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        lines.append("    " + ",".join("0x%02x" % b for b in chunk) + ",")
    lines.append("};")
    return "\n".join(lines)


def emit_dsc(name, w, h, data_len):
    return (
        "const lv_image_dsc_t %s = {\n"
        "    .header = {\n"
        "        .magic = LV_IMAGE_HEADER_MAGIC,\n"
        "        .cf = LV_COLOR_FORMAT_RGB565A8,\n"
        "        .flags = 0,\n"
        "        .w = %d,\n"
        "        .h = %d,\n"
        "        .stride = %d,\n"
        "        .reserved_2 = 0,\n"
        "    },\n"
        "    .data_size = %d,\n"
        "    .data = %s_map,\n"
        "    .reserved = NULL,\n"
        "};" % (name, w, h, w * 2, data_len, name)
    )


def scan_dir(rel):
    d = os.path.join(ICON_ROOT, rel)
    found = []
    for fn in os.listdir(d):
        m = re.match(r"^(\d+)\..*\.png$", fn)
        if m:
            found.append((int(m.group(1)), fn))
    found.sort()
    # 序号必须从 1 连续
    for expect, (idx, fn) in enumerate(found, start=1):
        if idx != expect:
            sys.exit("%s: 序号不连续，期望 %d，实际 %d（%s）" % (rel, expect, idx, fn))
    return [fn for _, fn in found]


def main():
    groups = {}  # prefix -> [symbols]
    c_parts = [
        "/* 自动生成：gen_icons.py —— 请勿手改；改图标后重跑脚本 */\n"
        "#include \"icons_gen.h\"\n",
    ]
    h_lines = [
        "#pragma once",
        "",
        "#include <stdbool.h>",
        "#include <stdint.h>",
        "",
        "#include \"lvgl.h\"",
        "",
        "#ifdef __cplusplus",
        "extern \"C\" {",
        "#endif",
        "",
    ]

    for rel, prefix, variants in RULES:
        files = scan_dir(rel)
        symbols = []
        for idx, fn in enumerate(files, start=1):
            im = load_rgba(os.path.join(ICON_ROOT, rel, fn))
            for size, suffix in variants:
                sym = "%s_%d%s" % (prefix, idx, suffix)
                scaled = resize_premultiplied(im, (size, size))
                data = rgb565a8_bytes(scaled)
                c_parts.append(emit_array(sym, data))
                c_parts.append(emit_dsc(sym, size, size, len(data)))
                h_lines.append("extern const lv_image_dsc_t %s;" % sym)
                symbols.append((size, suffix, sym))
        groups[prefix] = symbols
        h_lines.append("")

    # logo
    fn, prefix, variants = LOGO
    im = load_rgba(os.path.join(ICON_ROOT, fn))
    for size, suffix in variants:
        sym = "%s%s" % (prefix, suffix)
        scaled = resize_premultiplied(im, (size, size))
        data = rgb565a8_bytes(scaled)
        c_parts.append(emit_array(sym, data))
        c_parts.append(emit_dsc(sym, size, size, len(data)))
        h_lines.append("extern const lv_image_dsc_t %s;" % sym)
    h_lines.append("")

    # 电池符号（独立图标，不按索引取图）
    for fn, prefix, variants in BATT_ICONS:
        im = load_rgba(os.path.join(ICON_ROOT, fn))
        for size, suffix in variants:
            sym = "%s%s" % (prefix, suffix)
            scaled = resize_premultiplied(im, (size, size))
            data = rgb565a8_bytes(scaled)
            c_parts.append(emit_array(sym, data))
            c_parts.append(emit_dsc(sym, size, size, len(data)))
            h_lines.append("extern const lv_image_dsc_t %s;" % sym)
    h_lines.append("")

    # 关于页二维码
    for fn, prefix, variants in ABOUT_ICONS:
        im = load_rgba(os.path.join(ICON_ROOT, fn))
        for size, suffix in variants:
            sym = "%s%s" % (prefix, suffix)
            scaled = resize_premultiplied(im, (size, size))
            data = rgb565a8_bytes(scaled)
            c_parts.append(emit_array(sym, data))
            c_parts.append(emit_dsc(sym, size, size, len(data)))
            h_lines.append("extern const lv_image_dsc_t %s;" % sym)
    h_lines.append("")

    # 按索引取图（0-based；顺序 = docs/icons 文件序号，故可直接用模板 id/页号）
    menu_syms = [s for (_, _, s) in groups["ic_menu"]]
    tpl64 = [s for (_, sfx, s) in groups["ic_tpl"] if sfx == "_64"]
    tpl32 = [s for (_, sfx, s) in groups["ic_tpl"] if sfx == "_32"]
    c_parts.append("static const lv_image_dsc_t *const k_ic_menu[] = { %s };" % ", ".join("&" + s for s in menu_syms))
    c_parts.append("static const lv_image_dsc_t *const k_ic_tpl_64[] = { %s };" % ", ".join("&" + s for s in tpl64))
    c_parts.append("static const lv_image_dsc_t *const k_ic_tpl_32[] = { %s };" % ", ".join("&" + s for s in tpl32))
    c_parts.append(
        "\nconst lv_image_dsc_t *ui_icon_menu(uint8_t page)\n"
        "{\n"
        "    return (page < sizeof(k_ic_menu) / sizeof(k_ic_menu[0])) ? k_ic_menu[page] : NULL;\n"
        "}\n"
        "\nconst lv_image_dsc_t *ui_icon_tpl(uint8_t tpl, bool large)\n"
        "{\n"
        "    const lv_image_dsc_t *const *tab = large ? k_ic_tpl_64 : k_ic_tpl_32;\n"
        "    const size_t n = sizeof(k_ic_tpl_64) / sizeof(k_ic_tpl_64[0]);\n"
        "    return (tpl < n) ? tab[tpl] : NULL;\n"
        "}\n")

    h_lines += [
        "/* 按索引取图（0-based；顺序 = docs/icons 文件序号） */",
        "const lv_image_dsc_t *ui_icon_menu(uint8_t page);",
        "const lv_image_dsc_t *ui_icon_tpl(uint8_t tpl, bool large);",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ]

    with open(os.path.join(HERE, "icons_gen.c"), "w", encoding="utf-8") as f:
        f.write("\n".join(c_parts) + "\n")
    with open(os.path.join(HERE, "icons_gen.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(h_lines) + "\n")
    print("icons_gen.c/.h 已生成：menu=%d, tpl=%d, logo=1, batt=%d, about=%d" %
          (len(menu_syms), len(tpl64), len(BATT_ICONS), len(ABOUT_ICONS)))


if __name__ == "__main__":
    main()
