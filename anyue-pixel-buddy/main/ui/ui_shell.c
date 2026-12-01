/*
 * ANYUE Pixel Buddy — 全屏四模块系统 Shell
 *
 * - 彻底移除旧版 48px 顶栏与 52px 底部四 Tab 栏，每个模块独占 480×480 全屏。
 * - 线性分页顺序（首尾不循环）：笑虾虾 ↔ 天气与日历 ↔ 股票行情 ↔ 笑虾虾语音。
 * - 统一由 ui_gesture + ui_navigation 管理水平切页、上滑呼出 Settings、下滑回退与单击派发。
 */

#include "ui_shell.h"

#include <stddef.h>
#include "esp_log.h"
#include "ui_gesture.h"
#include "ui_market.h"
#include "ui_mascot.h"
#include "ui_navigation.h"
#include "ui_settings.h"
#include "ui_theme.h"
#include "ui_weather_calendar.h"

static const char *TAG = "ui_shell";

static bool s_display_suspended = false;

static void create_stage_placeholder(lv_obj_t *container,
                                     const char *title,
                                     const char *subtitle,
                                     const char *detail)
{
    lv_obj_t *card = lv_obj_create(container);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_size(card, 420, 220);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, -8);
    lv_obj_set_style_bg_color(card, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(card, 28, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 24, LV_PART_MAIN);

    lv_obj_t *accent = lv_obj_create(card);
    lv_obj_remove_style_all(accent);
    lv_obj_set_size(accent, 48, 4);
    lv_obj_align(accent, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_set_style_bg_color(accent, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(accent, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(accent, 2, LV_PART_MAIN);

    lv_obj_t *t_lbl = lv_label_create(card);
    lv_label_set_text(t_lbl, title);
    lv_obj_set_style_text_font(t_lbl, ui_theme_font_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(t_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(t_lbl, LV_ALIGN_TOP_MID, 0, 26);

    lv_obj_t *s_lbl = lv_label_create(card);
    lv_label_set_text(s_lbl, subtitle);
    lv_obj_set_style_text_font(s_lbl, ui_theme_font_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_MINT), LV_PART_MAIN);
    lv_obj_align(s_lbl, LV_ALIGN_CENTER, 0, 12);

    lv_obj_t *d_lbl = lv_label_create(card);
    lv_label_set_text(d_lbl, detail);
    lv_obj_set_style_text_font(d_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(d_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_align(d_lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
}

/* ---------------- 四个全屏模块页面生命周期适配器 ---------------- */

static void mascot_create(lv_obj_t *c) { ui_mascot_init(c); }
static void mascot_enter(void)         { ui_mascot_set_active(true); }
static void mascot_leave(void)         { ui_mascot_set_active(false); }
static bool mascot_tap(int32_t x, int32_t y)
{
    (void)x;
    (void)y;
    ui_mascot_on_tap();
    return true;
}

static void wc_create(lv_obj_t *c) { ui_weather_calendar_init(c); }
static void wc_enter(void)         { ui_weather_calendar_set_active(true); }
static void wc_leave(void)         { ui_weather_calendar_set_active(false); }
static bool wc_tap(int32_t x, int32_t y)
{
    (void)x;
    (void)y;
    ui_weather_calendar_on_tap();
    return true;
}

static void market_create(lv_obj_t *c) { ui_market_init(c); }
static void market_enter(void)         { ui_market_set_active(true); }
static void market_leave(void)         { ui_market_set_active(false); }
static bool market_tap(int32_t x, int32_t y)
{
    ui_market_on_tap(x, y);
    return true;
}

static void voice_create(lv_obj_t *c)
{
    create_stage_placeholder(c, "笑虾虾语音", "按住说话", "Stage 5 迁移：语音优先交互");
}

static const ui_page_ops_t k_page_mascot = {
    .id = UI_PAGE_MASCOT,
    .name = "笑虾虾",
    .create = mascot_create,
    .enter = mascot_enter,
    .suspend = mascot_leave,
    .resume = mascot_enter,
    .leave = mascot_leave,
    .destroy = NULL,
    .on_tap = mascot_tap,
};

static const ui_page_ops_t k_page_weather_calendar = {
    .id = UI_PAGE_WEATHER_CALENDAR,
    .name = "天气与日历",
    .create = wc_create,
    .enter = wc_enter,
    .suspend = wc_leave,
    .resume = wc_enter,
    .leave = wc_leave,
    .destroy = NULL,
    .on_tap = wc_tap,
};

static const ui_page_ops_t k_page_market = {
    .id = UI_PAGE_MARKET,
    .name = "股票行情",
    .create = market_create,
    .enter = market_enter,
    .suspend = market_leave,
    .resume = market_enter,
    .leave = market_leave,
    .destroy = NULL,
    .on_tap = market_tap,
};

static const ui_page_ops_t k_page_voice = {
    .id = UI_PAGE_VOICE,
    .name = "笑虾虾语音",
    .create = voice_create,
    .enter = NULL,
    .suspend = NULL,
    .resume = NULL,
    .leave = NULL,
    .destroy = NULL,
    .on_tap = NULL,
};

/* ---------------- 统一全局手势路由 ---------------- */

static void on_global_gesture(ui_gesture_type_t gesture, int32_t x, int32_t y)
{
    if (ui_settings_is_open()) {
        if (gesture == UI_GESTURE_SWIPE_DOWN && ui_settings_is_at_top()) {
            ui_settings_close();
        }
        return;
    }

    switch (gesture) {
    case UI_GESTURE_SWIPE_LEFT:
    case UI_GESTURE_SWIPE_RIGHT:
        (void)ui_navigation_handle_swipe(gesture);
        break;
    case UI_GESTURE_SWIPE_UP:
        ui_navigation_suspend_active();
        ui_settings_open();
        break;
    case UI_GESTURE_TAP:
        ui_navigation_dispatch_tap(x, y);
        break;
    default:
        break;
    }
}

void ui_shell_init(lv_obj_t *parent)
{
    ui_theme_init();
    ui_navigation_init(parent);

    ui_navigation_register_page(&k_page_mascot);
    ui_navigation_register_page(&k_page_weather_calendar);
    ui_navigation_register_page(&k_page_market);
    ui_navigation_register_page(&k_page_voice);

    ui_navigation_go_to(UI_PAGE_MASCOT, false);
    ui_gesture_init(on_global_gesture);
    ESP_LOGI(TAG, "全屏四模块系统 Shell 已就绪（无 Tab 栏 · 线性滑动 · 上滑设置）");
}

void ui_shell_switch_app(ui_app_id_t app)
{
    if ((int)app < 0 || app >= UI_APP_COUNT) {
        return;
    }
    ui_navigation_go_to((ui_page_id_t)app, true);
}

ui_app_id_t ui_shell_active_app(void)
{
    return (ui_app_id_t)ui_navigation_active_page();
}

void ui_shell_on_settings_closed(void)
{
    ui_navigation_resume_active();
}

void ui_shell_set_display_suspended(bool suspended)
{
    if (suspended == s_display_suspended) {
        return;
    }
    s_display_suspended = suspended;
    if (suspended) {
        ui_navigation_suspend_active();
    } else {
        ui_navigation_resume_active();
    }
}
