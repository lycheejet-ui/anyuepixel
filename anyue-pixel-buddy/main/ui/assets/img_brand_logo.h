#pragma once

/*
 * 本文件由 tools/gen_brand_assets.py 自动生成，请勿手工修改。
 * 字形与红色弧线全部取自 logo_anim_pack 原始 Logo 位图，
 * 未重绘、未替换字体、未改变比例与弧线形状。
 */

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 「悦」字形 */
extern const lv_image_dsc_t img_brand_yue;
#define IMG_BRAND_YUE_W 110
#define IMG_BRAND_YUE_H 112

/* 「先」字形 */
extern const lv_image_dsc_t img_brand_xian;
#define IMG_BRAND_XIAN_W 112
#define IMG_BRAND_XIAN_H 110

/* 「行」字形 */
extern const lv_image_dsc_t img_brand_xing;
#define IMG_BRAND_XING_W 118
#define IMG_BRAND_XING_H 113

/* 品牌红弧 */
extern const lv_image_dsc_t img_brand_arc;
#define IMG_BRAND_ARC_W 115
#define IMG_BRAND_ARC_H 61

/* 高光扫过条 */
extern const lv_image_dsc_t img_brand_glint;
#define IMG_BRAND_GLINT_W 56
#define IMG_BRAND_GLINT_H 150

/* 各元素在原 Logo 480×480 画布中的绝对坐标，用于还原原始版式 */
#define BRAND_YUE_X  58
#define BRAND_YUE_Y  191
#define BRAND_XIAN_X  181
#define BRAND_XIAN_Y  194
#define BRAND_XING_X  306
#define BRAND_XING_Y  192
#define BRAND_ARC_X  49
#define BRAND_ARC_Y  155

/* 品牌色（sRGB） */
#define BRAND_COLOR_TEXT  0xF0F5FA
#define BRAND_COLOR_ARC   0xED0006
#define BRAND_COLOR_BG    0x0B1620

#ifdef __cplusplus
}
#endif
