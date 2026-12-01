#pragma once

/*
 * 统一视觉主题与字体管理入口（Theme / Typography Manager）
 */

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_THEME_COLOR_BG_OLED      0x0B1620
#define UI_THEME_COLOR_SURFACE      0x131E29
#define UI_THEME_COLOR_CARD         0x162433
#define UI_THEME_COLOR_BORDER       0x243447
#define UI_THEME_COLOR_BRAND_RED    0xED0006
#define UI_THEME_COLOR_TEXT_PRIMARY 0xFAF7F0
#define UI_THEME_COLOR_TEXT_SUB     0xD4DFE5
#define UI_THEME_COLOR_TEXT_MUTED   0x94A3B8
#define UI_THEME_COLOR_ACCENT_MINT  0x7CFFD6
#define UI_THEME_COLOR_ACCENT_CYAN  0x6ED3C5
#define UI_THEME_COLOR_MARKET_RED   0xE86B6F
#define UI_THEME_COLOR_MARKET_GREEN 0x4DC496
#define UI_THEME_COLOR_AMBER        0xE6A94A

void ui_theme_init(void);

const lv_font_t *ui_theme_font_page_title(void); /* 36px SemiBold */
const lv_font_t *ui_theme_font_title(void);      /* 36px SemiBold */
const lv_font_t *ui_theme_font_label(void);      /* 32px SemiBold */
const lv_font_t *ui_theme_font_body(void);       /* 30px Medium */
const lv_font_t *ui_theme_font_sub(void);        /* 24px Medium */
const lv_font_t *ui_theme_font_meta(void);       /* 22px Medium */
const lv_font_t *ui_theme_font_num_lg(void);     /* 96px SemiBold */
const lv_font_t *ui_theme_font_num_56(void);     /* 56px SemiBold */
const lv_font_t *ui_theme_font_num_md(void);     /* 36px SemiBold */

#ifdef __cplusplus
}
#endif
