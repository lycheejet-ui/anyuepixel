/*
 * 全中文大砖块系统设置覆盖层（Stage 6）
 *
 * - 任意主模块上滑呼出、位于顶部时下滑或点击左上角大「返回」键退出。
 * - 全部文案采用简体中文（零英文标签，零 < 18px 字体），大触控热区、直接操作。
 * - 整合屏幕亮度/音量（拖动实时调节、松手落盘 NVS）、静音、自动息屏循环切换、
 *   天气城市快速切换、实时电池续航估算、立即息屏、关机与硬件诊断入口。
 */

#include "ui_settings.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "power_logic.h"
#include "power_manager.h"
#include "settings_store.h"
#include "ui_gesture.h"
#include "ui_hw_baseline.h"
#include "ui_shell.h"
#include "ui_theme.h"
#include "ui_wifi.h"
#include "weather_service.h"
#include "wifi_manager.h"

static const char *TAG = "ui_settings";

#define SETTINGS_SLIDE_MS 200U

static lv_obj_t *s_overlay;
static lv_obj_t *s_list;

static lv_obj_t *s_brightness_val_lbl;
static lv_obj_t *s_brightness_slider;
static lv_obj_t *s_volume_val_lbl;
static lv_obj_t *s_volume_slider;
static lv_obj_t *s_mute_btn;
static lv_obj_t *s_mute_lbl;

static lv_obj_t *s_wifi_sub_lbl;
static lv_obj_t *s_timeout_sub_lbl;
static lv_obj_t *s_city_sub_lbl;
static lv_obj_t *s_batt_val_lbl;
static lv_obj_t *s_runtime_sub_lbl;

static bool s_syncing;
static bool s_open;

static void anim_set_overlay_y(void *var, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)var, v);
}

static void on_close_anim_completed(lv_anim_t *a)
{
    (void)a;
    if (!s_open && s_overlay != NULL) {
        lv_obj_set_hidden(s_overlay, true);
    }
}

static void on_slider_gesture_lock(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        ui_gesture_set_locked(true);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        ui_gesture_set_locked(false);
    }
}

static void sync_mute_button_visual(bool muted)
{
    if (s_mute_btn == NULL || s_mute_lbl == NULL) {
        return;
    }
    if (muted) {
        lv_obj_set_style_bg_color(s_mute_btn, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_mute_btn, lv_color_hex(0xFF6B70), LV_PART_MAIN);
        lv_label_set_text(s_mute_lbl, "已静音");
    } else {
        lv_obj_set_style_bg_color(s_mute_btn, lv_color_hex(0x1C2B3B), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_mute_btn, lv_color_hex(0x30455A), LV_PART_MAIN);
        lv_label_set_text(s_mute_lbl, "静音");
    }
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

static void on_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_settings_close();
    }
}

static void on_brightness_changed(lv_event_t *e)
{
    if (s_syncing) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    int32_t val = lv_slider_get_value(s_brightness_slider);
    if (s_brightness_val_lbl != NULL) {
        lv_label_set_text_fmt(s_brightness_val_lbl, "%" PRId32 "%%", val);
    }
    if (code == LV_EVENT_VALUE_CHANGED) {
        power_manager_set_brightness((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        power_manager_set_brightness((uint8_t)val, true);
    }
}

static void on_volume_changed(lv_event_t *e)
{
    if (s_syncing) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    int32_t val = lv_slider_get_value(s_volume_slider);
    if (s_volume_val_lbl != NULL) {
        lv_label_set_text_fmt(s_volume_val_lbl, "%" PRId32 "%%", val);
    }
    if (code == LV_EVENT_VALUE_CHANGED) {
        power_manager_set_volume((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        power_manager_set_volume((uint8_t)val, true);
    }
}

static void on_mute_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    bool next_mute = !snap.muted;
    (void)power_manager_set_mute(next_mute);
    sync_mute_button_visual(next_mute);
}

static void on_wifi_tile_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "打开无线网络配置面板");
        ui_wifi_open();
    }
}

static void on_timeout_tile_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    uint16_t next = power_next_timeout_sec(snap.screen_timeout_sec);
    if (power_manager_set_timeout_sec(next) == ESP_OK && s_timeout_sub_lbl != NULL) {
        lv_label_set_text(s_timeout_sub_lbl, power_format_timeout_zh(next));
    }
}

static void on_city_tile_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_settings_t st;
    settings_store_get(&st);
    const char *next_city = power_next_city_id(st.weather_city_id);
    if (weather_service_set_city(next_city) == ESP_OK && s_city_sub_lbl != NULL) {
        lv_label_set_text(s_city_sub_lbl, power_city_zh_name(next_city));
    }
}

static void on_screen_off_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "用户点击立即息屏");
        power_manager_enter_display_off();
    }
}

static void on_power_off_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "用户点击系统关机");
        power_manager_request_shutdown();
    }
}

static void on_diagnostics_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_hw_baseline_show_diagnostics();
    }
}

/* ------------------------------------------------------------------ */
/* UI 构造辅助                                                         */
/* ------------------------------------------------------------------ */

static lv_obj_t *create_card(lv_obj_t *parent, int32_t w, int32_t h, int32_t radius)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_radius(card, radius, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(card, 18, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(card, 14, LV_PART_MAIN);
    return card;
}

static lv_obj_t *create_tile_btn(lv_obj_t *parent,
                                 const char *title_txt,
                                 const char *sub_txt,
                                 uint32_t sub_color_hex,
                                 lv_event_cb_t cb,
                                 lv_obj_t **out_sub_lbl)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_size(btn, 212, 98);
    lv_obj_set_style_bg_color(btn, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 22, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(btn, 18, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(btn, 16, LV_PART_MAIN);
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    } else {
        lv_obj_set_clickable(btn, false);
    }

    lv_obj_t *t = lv_label_create(btn);
    lv_label_set_text(t, title_txt);
    lv_obj_set_style_text_font(t, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *s = lv_label_create(btn);
    lv_label_set_text(s, sub_txt);
    lv_obj_set_style_text_font(s, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s, lv_color_hex(sub_color_hex), LV_PART_MAIN);
    lv_obj_set_width(s, 174);
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    if (out_sub_lbl != NULL) {
        *out_sub_lbl = s;
    }
    return btn;
}

static lv_obj_t *create_wide_action_btn(lv_obj_t *parent,
                                        int32_t w,
                                        int32_t h,
                                        uint32_t bg_hex,
                                        uint32_t border_hex,
                                        uint32_t txt_hex,
                                        const char *txt,
                                        lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(border_hex), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 18, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(txt_hex), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

void ui_settings_init(lv_obj_t *parent)
{
    if (s_overlay != NULL) {
        return;
    }

    s_overlay = lv_obj_create(parent);
    lv_obj_set_scrollable(s_overlay, false);
    lv_obj_set_size(s_overlay, 480, 480);
    lv_obj_set_pos(s_overlay, 0, 480);
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_overlay, true);
    s_open = false;

    /* 顶部栏：微弱下滑提示条 + 返回按键 + 系统设置标题 */
    lv_obj_t *header = lv_obj_create(s_overlay);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_size(header, 480, 68);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(header, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);

    lv_obj_t *grab = lv_obj_create(header);
    lv_obj_remove_style_all(grab);
    lv_obj_set_size(grab, 44, 4);
    lv_obj_align(grab, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_set_style_bg_color(grab, lv_color_hex(0x3A4D61), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(grab, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(grab, 2, LV_PART_MAIN);

    lv_obj_t *back_btn = lv_button_create(header);
    lv_obj_set_size(back_btn, 84, 42);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 20, 4);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x192736), LV_PART_MAIN);
    lv_obj_set_style_border_width(back_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(0x2B4056), LV_PART_MAIN);
    lv_obj_set_style_radius(back_btn, 14, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(back_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn, on_back_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, "返回");
    lv_obj_set_style_text_font(back_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "系统设置");
    lv_obj_set_style_text_font(title, ui_theme_font_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 4);

    /* 可滚动大砖块容器 */
    s_list = lv_obj_create(s_overlay);
    lv_obj_set_size(s_list, 480, 412);
    lv_obj_set_pos(s_list, 0, 68);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_list, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_left(s_list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_list, 14, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);

    /* 1. 屏幕亮度滑条卡片 */
    lv_obj_t *br_card = create_card(s_list, 440, 86, 20);
    lv_obj_t *br_lbl = lv_label_create(br_card);
    lv_label_set_text(br_lbl, "屏幕亮度");
    lv_obj_set_style_text_font(br_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(br_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(br_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_brightness_val_lbl = lv_label_create(br_card);
    lv_label_set_text(s_brightness_val_lbl, "65%");
    lv_obj_set_style_text_font(s_brightness_val_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_brightness_val_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_brightness_val_lbl, LV_ALIGN_TOP_RIGHT, 0, 0);

    s_brightness_slider = lv_slider_create(br_card);
    lv_slider_set_range(s_brightness_slider, 10, 100);
    lv_obj_set_size(s_brightness_slider, 396, 18);
    lv_obj_align(s_brightness_slider, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_bg_color(s_brightness_slider, lv_color_hex(0x233344), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_brightness_slider, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_brightness_slider, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_add_event_cb(s_brightness_slider, on_brightness_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_brightness_changed, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_PRESS_LOST, NULL);

    /* 2. 扬声器音量与静音切换卡片 */
    lv_obj_t *vol_card = create_card(s_list, 440, 104, 20);
    lv_obj_t *vol_lbl = lv_label_create(vol_card);
    lv_label_set_text(vol_lbl, "扬声器音量");
    lv_obj_set_style_text_font(vol_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(vol_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(vol_lbl, LV_ALIGN_TOP_LEFT, 0, 4);

    s_volume_val_lbl = lv_label_create(vol_card);
    lv_label_set_text(s_volume_val_lbl, "60%");
    lv_obj_set_style_text_font(s_volume_val_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_volume_val_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_volume_val_lbl, LV_ALIGN_TOP_RIGHT, -96, 4);

    s_mute_btn = lv_button_create(vol_card);
    lv_obj_set_size(s_mute_btn, 84, 34);
    lv_obj_align(s_mute_btn, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_set_style_bg_opa(s_mute_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_mute_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_radius(s_mute_btn, 14, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(s_mute_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(s_mute_btn, on_mute_clicked, LV_EVENT_CLICKED, NULL);

    s_mute_lbl = lv_label_create(s_mute_btn);
    lv_label_set_text(s_mute_lbl, "静音");
    lv_obj_set_style_text_font(s_mute_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_mute_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(s_mute_lbl);
    sync_mute_button_visual(false);

    s_volume_slider = lv_slider_create(vol_card);
    lv_slider_set_range(s_volume_slider, 0, 100);
    lv_obj_set_size(s_volume_slider, 396, 18);
    lv_obj_align(s_volume_slider, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_bg_color(s_volume_slider, lv_color_hex(0x233344), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_volume_slider, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_volume_slider, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_add_event_cb(s_volume_slider, on_volume_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_volume_changed, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_PRESS_LOST, NULL);

    /* 3. 第一组 2×2 大砖块：无线网络 + 自动息屏 */
    lv_obj_t *row_tiles_1 = lv_obj_create(s_list);
    lv_obj_remove_style_all(row_tiles_1);
    lv_obj_set_scrollable(row_tiles_1, false);
    lv_obj_set_size(row_tiles_1, 440, 98);
    lv_obj_set_flex_flow(row_tiles_1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_tiles_1, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_tile_btn(row_tiles_1, "无线网络", "未配置", UI_THEME_COLOR_TEXT_MUTED,
                    on_wifi_tile_clicked, &s_wifi_sub_lbl);
    create_tile_btn(row_tiles_1, "自动息屏", "1分钟", UI_THEME_COLOR_AMBER,
                    on_timeout_tile_clicked, &s_timeout_sub_lbl);

    /* 4. 第二组 2×2 大砖块：天气城市 + 电池续航 */
    lv_obj_t *row_tiles_2 = lv_obj_create(s_list);
    lv_obj_remove_style_all(row_tiles_2);
    lv_obj_set_scrollable(row_tiles_2, false);
    lv_obj_set_size(row_tiles_2, 440, 98);
    lv_obj_set_flex_flow(row_tiles_2, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_tiles_2, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_tile_btn(row_tiles_2, "天气城市", "广州", UI_THEME_COLOR_ACCENT_CYAN,
                    on_city_tile_clicked, &s_city_sub_lbl);

    lv_obj_t *batt_tile = create_card(row_tiles_2, 212, 98, 22);
    lv_obj_set_clickable(batt_tile, false);
    lv_obj_set_style_pad_hor(batt_tile, 18, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(batt_tile, 14, LV_PART_MAIN);

    s_batt_val_lbl = lv_label_create(batt_tile);
    lv_label_set_text(s_batt_val_lbl, "电量 检测中");
    lv_obj_set_style_text_font(s_batt_val_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_batt_val_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_width(s_batt_val_lbl, 174);
    lv_label_set_long_mode(s_batt_val_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_batt_val_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_runtime_sub_lbl = lv_label_create(batt_tile);
    lv_label_set_text(s_runtime_sub_lbl, "续航估算中");
    lv_obj_set_style_text_font(s_runtime_sub_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_runtime_sub_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_MINT), LV_PART_MAIN);
    lv_obj_set_width(s_runtime_sub_lbl, 174);
    lv_label_set_long_mode(s_runtime_sub_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_runtime_sub_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* 5. 电源操作双大砖块：立即息屏 + 系统关机 */
    lv_obj_t *row_pwr = lv_obj_create(s_list);
    lv_obj_remove_style_all(row_pwr);
    lv_obj_set_scrollable(row_pwr, false);
    lv_obj_set_size(row_pwr, 440, 62);
    lv_obj_set_flex_flow(row_pwr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_pwr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_wide_action_btn(row_pwr, 212, 62, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "立即息屏", on_screen_off_clicked);
    create_wide_action_btn(row_pwr, 212, 62, 0x4A171C, UI_THEME_COLOR_BRAND_RED,
                           0xFFD6D8, "系统关机", on_power_off_clicked);

    /* 6. 底部硬件诊断入口 */
    lv_obj_t *diag_btn = lv_button_create(s_list);
    lv_obj_set_size(diag_btn, 440, 58);
    lv_obj_set_style_bg_color(diag_btn, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(diag_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(diag_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(diag_btn, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(diag_btn, 18, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(diag_btn, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(diag_btn, 18, LV_PART_MAIN);
    lv_obj_add_event_cb(diag_btn, on_diagnostics_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *diag_left = lv_label_create(diag_btn);
    lv_label_set_text(diag_left, "硬件诊断与系统信息");
    lv_obj_set_style_text_font(diag_left, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_left, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(diag_left, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *diag_right = lv_label_create(diag_btn);
    lv_label_set_text(diag_right, "打开");
    lv_obj_set_style_text_font(diag_right, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_right, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_align(diag_right, LV_ALIGN_RIGHT_MID, 0, 0);

    ui_wifi_init(parent);
    ESP_LOGI(TAG, "全中文大砖块系统设置层已创建");
}

void ui_settings_open(void)
{
    if (s_overlay == NULL) {
        return;
    }

    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);

    s_syncing = true;
    lv_slider_set_value(s_brightness_slider, snap.brightness, LV_ANIM_OFF);
    lv_label_set_text_fmt(s_brightness_val_lbl, "%u%%", (unsigned)snap.brightness);

    lv_slider_set_value(s_volume_slider, snap.volume, LV_ANIM_OFF);
    lv_label_set_text_fmt(s_volume_val_lbl, "%u%%", (unsigned)snap.volume);

    sync_mute_button_visual(snap.muted);
    lv_label_set_text(s_timeout_sub_lbl, power_format_timeout_zh(snap.screen_timeout_sec));
    s_syncing = false;

    ui_settings_refresh(&snap);

    s_open = true;
    if (s_list != NULL) {
        lv_obj_scroll_to_y(s_list, 0, LV_ANIM_OFF);
    }
    lv_obj_set_hidden(s_overlay, false);
    lv_obj_move_foreground(s_overlay);

    lv_anim_delete(s_overlay, anim_set_overlay_y);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_overlay);
    lv_anim_set_exec_cb(&a, anim_set_overlay_y);
    lv_anim_set_values(&a, lv_obj_get_y(s_overlay), 0);
    lv_anim_set_duration(&a, SETTINGS_SLIDE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

void ui_settings_close(void)
{
    if (s_overlay == NULL || !s_open) {
        return;
    }

    s_open = false;
    ui_gesture_set_locked(false);
    ui_shell_on_settings_closed();

    lv_anim_delete(s_overlay, anim_set_overlay_y);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_overlay);
    lv_anim_set_exec_cb(&a, anim_set_overlay_y);
    lv_anim_set_values(&a, lv_obj_get_y(s_overlay), 480);
    lv_anim_set_duration(&a, SETTINGS_SLIDE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, on_close_anim_completed);
    lv_anim_start(&a);
}

bool ui_settings_is_open(void)
{
    return s_open;
}

bool ui_settings_is_at_top(void)
{
    if (s_list == NULL) {
        return true;
    }
    return lv_obj_get_scroll_y(s_list) <= 2;
}

static void refresh_wifi_and_city_labels(void)
{
    if (s_wifi_sub_lbl != NULL) {
        wifi_mgr_status_t st;
        wifi_manager_get_status(&st);
        if (st.connected) {
            lv_label_set_text(s_wifi_sub_lbl, st.ssid);
            lv_obj_set_style_text_color(s_wifi_sub_lbl, lv_color_hex(UI_THEME_COLOR_MARKET_GREEN), LV_PART_MAIN);
        } else if (st.ssid[0] != '\0') {
            lv_label_set_text_fmt(s_wifi_sub_lbl, "重连 · %s", st.ssid);
            lv_obj_set_style_text_color(s_wifi_sub_lbl, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
        } else if (st.has_saved_config) {
            lv_label_set_text(s_wifi_sub_lbl, "未连接");
            lv_obj_set_style_text_color(s_wifi_sub_lbl, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
        } else {
            lv_label_set_text(s_wifi_sub_lbl, "未配置");
            lv_obj_set_style_text_color(s_wifi_sub_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        }
    }

    if (s_city_sub_lbl != NULL) {
        app_settings_t cfg;
        settings_store_get(&cfg);
        lv_label_set_text(s_city_sub_lbl, power_city_zh_name(cfg.weather_city_id));
    }
}

void ui_settings_refresh(const power_snapshot_t *snap)
{
    refresh_wifi_and_city_labels();

    if (snap == NULL || s_batt_val_lbl == NULL || s_runtime_sub_lbl == NULL) {
        return;
    }

    if (s_timeout_sub_lbl != NULL) {
        lv_label_set_text(s_timeout_sub_lbl, power_format_timeout_zh(snap->screen_timeout_sec));
    }

    char batt_buf[32] = {0};
    power_format_battery_zh(snap->pmu.ready, snap->pmu.batt_connected,
                            snap->pmu.soc_percent, snap->pmu.charging,
                            snap->pmu.vbus_in, batt_buf, sizeof(batt_buf));
    lv_label_set_text_fmt(s_batt_val_lbl, "电量 %s", batt_buf);

    char rt_buf[32] = {0};
    power_format_runtime_zh(snap->pmu.ready, snap->pmu.batt_connected,
                            (int)snap->runtime_state, snap->est_minutes,
                            rt_buf, sizeof(rt_buf));
    lv_label_set_text(s_runtime_sub_lbl, rt_buf);
}
