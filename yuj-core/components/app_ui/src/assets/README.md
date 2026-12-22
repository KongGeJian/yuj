# UI 图标资源

- **源图唯一真源**：`yuj-core/docs/icons/`（保留母版 PNG，供查证）
  - `0.主菜单/N.名称.png`：一级页图标，序号 = 页序号（1–5）
  - `1.模型管理/N.名称.png`：模型模板图标，序号 = 模板 id（1–7，与 `svc_model.h` 枚举顺序一致）
  - `logo.png`：开机 logo
  - `慢充.png` / `快充.png` / `故障.png`：状态栏电池左侧符号，10×10（与百分比槽位互斥）
  - `5.系统设置/联系我们.png`：关于页服务支持二维码（暂为占位素材），112×112
  - 源图必须是**透明背景 PNG**（白底抠图在素材整理阶段完成，不在本脚本内做）
- **生成脚本**：`gen_icons.py`（只做缩放 + LVGL C 数组转换，RGB565A8）
  - 依赖：`pip3 install pillow`
  - 运行：`python3 yuj-core/components/app_ui/src/assets/gen_icons.py`
  - 输出：`icons_gen.c` / `icons_gen.h`（编译进固件，改图后重跑脚本并重新编译）
- **取图方式**：按索引，不维护文件→符号映射表
  - `ui_icon_menu(page)`：一级页图标（0-based）
  - `ui_icon_tpl(tpl, large)`：模板图标（0-based；`large=true` 64×64，`false` 32×32）
  - `ic_batt_slow/fast/fault`：电池符号（直接引用，10×10）
  - `ic_about_qr`：关于页二维码（直接引用，112×112）
- 尺寸：一级页 96×96；模板 64×64（AB 主页等）/ 32×32（列表行）；电池符号 10×10
- 新增模板：在 `1.模型管理/` 追加 `8.xxx.png`，同步扩展 `yjc_template_id_t`，重跑脚本即可
