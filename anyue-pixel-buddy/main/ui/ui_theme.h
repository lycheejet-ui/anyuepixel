#pragma once

/*
 * 统一视觉主题与字体管理入口（Theme / Typography Manager）
 *
 * - 集中提供 480×480 AMOLED 规范色彩与字体回退链，避免各页面各自管理字体。
 * - Stage 1 复用既有构建期 Noto Sans SC C 字库；Stages 2–5 升级 26/32/64/96 px 字体时
 *   直接在本模块替换挂载，上层页面零接口改动。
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

/**
 * @brief 初始化主题与统一字体回退链
 */
void ui_theme_init(void);

const lv_font_t *ui_theme_font_title(void);
const lv_font_t *ui_theme_font_body(void);
const lv_font_t *ui_theme_font_num_lg(void);
const lv_font_t *ui_theme_font_num_md(void);

#ifdef __cplusplus
}
#endif
