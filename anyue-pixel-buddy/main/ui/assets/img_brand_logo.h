#pragma once

/*
 * 本文件由 tools/gen_brand_assets.py 自动生成，请勿手工修改。
 * 红弧、「悦先行」主字形与「广州安粤」公司名全部取自
 * yuexianxing_anyue_pack_v2 原始 lockup 位图，
 * 未重绘、未替换字体、未改变比例与版式。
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

/* 公司名「广」字形 */
extern const lv_image_dsc_t img_brand_comp_guang;
#define IMG_BRAND_COMP_GUANG_W 41
#define IMG_BRAND_COMP_GUANG_H 44

/* 公司名「州」字形 */
extern const lv_image_dsc_t img_brand_comp_zhou;
#define IMG_BRAND_COMP_ZHOU_W 40
#define IMG_BRAND_COMP_ZHOU_H 41

/* 公司名「安」字形 */
extern const lv_image_dsc_t img_brand_comp_an;
#define IMG_BRAND_COMP_AN_W 40
#define IMG_BRAND_COMP_AN_H 43

/* 公司名「粤」字形 */
extern const lv_image_dsc_t img_brand_comp_yue;
#define IMG_BRAND_COMP_YUE_W 40
#define IMG_BRAND_COMP_YUE_H 43

/* 品牌红弧 */
extern const lv_image_dsc_t img_brand_arc;
#define IMG_BRAND_ARC_W 115
#define IMG_BRAND_ARC_H 61

/* 薄荷绿高光扫过条 */
extern const lv_image_dsc_t img_brand_glint;
#define IMG_BRAND_GLINT_W 56
#define IMG_BRAND_GLINT_H 227

/* 各元素在原 Logo 480×480 画布中的绝对坐标，用于还原原始版式 */
#define BRAND_YUE_X  62
#define BRAND_YUE_Y  156
#define BRAND_XIAN_X  185
#define BRAND_XIAN_Y  159
#define BRAND_XING_X  310
#define BRAND_XING_Y  157
#define BRAND_COMP_GUANG_X  111
#define BRAND_COMP_GUANG_Y  303
#define BRAND_COMP_ZHOU_X  183
#define BRAND_COMP_ZHOU_Y  305
#define BRAND_COMP_AN_X  256
#define BRAND_COMP_AN_Y  303
#define BRAND_COMP_YUE_X  328
#define BRAND_COMP_YUE_Y  303
#define BRAND_ARC_X  53
#define BRAND_ARC_Y  120

/* 整体视觉包围盒（红弧 + 悦先行 + 广州安粤，供高光裁剪使用） */
#define BRAND_LOCKUP_X  53
#define BRAND_LOCKUP_Y  120
#define BRAND_LOCKUP_W  375
#define BRAND_LOCKUP_H  227

/* 品牌色（sRGB，取自 yuexianxing_anyue_pack_v2 dark 主题） */
#define BRAND_COLOR_TEXT     0xF0F5FA
#define BRAND_COLOR_COMPANY  0xC4D0DB
#define BRAND_COLOR_ARC      0xED0006
#define BRAND_COLOR_BG       0x0B1620
#define BRAND_COLOR_GLINT    0x7CFFD6

#ifdef __cplusplus
}
#endif
