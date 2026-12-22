#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_image_dsc_t ic_menu_1;
extern const lv_image_dsc_t ic_menu_2;
extern const lv_image_dsc_t ic_menu_3;
extern const lv_image_dsc_t ic_menu_4;
extern const lv_image_dsc_t ic_menu_5;

extern const lv_image_dsc_t ic_tpl_1_64;
extern const lv_image_dsc_t ic_tpl_1_32;
extern const lv_image_dsc_t ic_tpl_2_64;
extern const lv_image_dsc_t ic_tpl_2_32;
extern const lv_image_dsc_t ic_tpl_3_64;
extern const lv_image_dsc_t ic_tpl_3_32;
extern const lv_image_dsc_t ic_tpl_4_64;
extern const lv_image_dsc_t ic_tpl_4_32;
extern const lv_image_dsc_t ic_tpl_5_64;
extern const lv_image_dsc_t ic_tpl_5_32;
extern const lv_image_dsc_t ic_tpl_6_64;
extern const lv_image_dsc_t ic_tpl_6_32;
extern const lv_image_dsc_t ic_tpl_7_64;
extern const lv_image_dsc_t ic_tpl_7_32;

extern const lv_image_dsc_t ic_logo;

extern const lv_image_dsc_t ic_batt_slow;
extern const lv_image_dsc_t ic_batt_fast;
extern const lv_image_dsc_t ic_batt_fault;

extern const lv_image_dsc_t ic_about_qr;

/* 按索引取图（0-based；顺序 = docs/icons 文件序号） */
const lv_image_dsc_t *ui_icon_menu(uint8_t page);
const lv_image_dsc_t *ui_icon_tpl(uint8_t tpl, bool large);

#ifdef __cplusplus
}
#endif

