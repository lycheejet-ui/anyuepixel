/*
 * 四应用轻量 UI Shell（替代单页写死，保持极简零框架开销）
 *
 * 屏幕分区：
 *  - 顶部 y=0..48   ：系统状态栏（ui_hw_baseline）
 *  - 中部 y=48..428 ：480×380 应用主视口（Pet / Clock & Weather / Market / Voice）
 *  - 底部 y=428..480：480×52  四应用切换栏（小悦 / 天气 / 行情 / 语音）
 *  - 覆盖层         ：系统设置、Wi-Fi、硬件诊断、城市选择等均覆盖于全屏之上
 */

#include "ui_shell.h"

#include <stddef.h>
#include <stdint.h>

#include "esp_log.h"
#include "power_manager.h"
#include "ui_clock_weather.h"
#include "ui_fonts.h"
#include "ui_pet.h"

static const char *TAG = "ui_shell";

#define SHELL_VIEW_TOP      48
#define SHELL_VIEW_H        380
#define SHELL_DOCK_TOP      428
#define SHELL_DOCK_H        52
#define SHELL_TAB_W         120

#define SHELL_COLOR_BG      0x0B1620
#define SHELL_COLOR_DOCK    0x0D192B
#define SHELL_COLOR_CARD    0x111F3D
#define SHELL_COLOR_BORDER  0x1E3A5F
#define SHELL_COLOR_ACTIVE  0x162B4D
#define SHELL_COLOR_CYAN    0x22D3EE
#define SHELL_COLOR_RED     0xED0006
#define SHELL_COLOR_TEXT    0xF8FAFC
#define SHELL_COLOR_MUTED   0x94A3B8

static const char *const k_tab_titles[UI_APP_COUNT] = {
    "小悦",
    "天气",
    "行情",
    "语音",
};

static ui_app_id_t s_active = UI_APP_PET;
static lv_obj_t *s_market_view;
static lv_obj_t *s_voice_view;
static lv_obj_t *s_tab_btns[UI_APP_COUNT];
static lv_obj_t *s_tab_lbls[UI_APP_COUNT];
static lv_obj_t *s_tab_bars[UI_APP_COUNT];

static lv_obj_t *create_placeholder_view(lv_obj_t *parent,
                                         const char *title,
                                         const char *subtitle,
                                         const char *detail)
{
    lv_obj_t *view = lv_obj_create(parent);
    lv_obj_set_scrollable(view, false);
    lv_obj_set_size(view, 480, SHELL_VIEW_H);
    lv_obj_set_pos(view, 0, SHELL_VIEW_TOP);
    lv_obj_set_style_bg_color(view, lv_color_hex(SHELL_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(view, 0, LV_PART_MAIN);
    lv_obj_set_hidden(view, true);

    lv_obj_t *card = lv_obj_create(view);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_size(card, 436, 204);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(SHELL_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(card, 14, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(SHELL_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 20, LV_PART_MAIN);

    lv_obj_t *accent = lv_obj_create(card);
    lv_obj_remove_style_all(accent);
    lv_obj_set_size(accent, 48, 4);
    lv_obj_align(accent, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(accent, lv_color_hex(SHELL_COLOR_RED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(accent, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(accent, 2, LV_PART_MAIN);

    lv_obj_t *t_lbl = lv_label_create(card);
    lv_label_set_text(t_lbl, title);
    lv_obj_set_style_text_font(t_lbl, ui_font_title_22(), LV_PART_MAIN);
    lv_obj_set_style_text_color(t_lbl, lv_color_hex(SHELL_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_align(t_lbl, LV_ALIGN_TOP_MID, 0, 26);

    lv_obj_t *s_lbl = lv_label_create(card);
    lv_label_set_text(s_lbl, subtitle);
    lv_obj_set_style_text_font(s_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_lbl, lv_color_hex(SHELL_COLOR_CYAN), LV_PART_MAIN);
    lv_obj_align(s_lbl, LV_ALIGN_CENTER, 0, 10);

    lv_obj_t *d_lbl = lv_label_create(card);
    lv_label_set_text(d_lbl, detail);
    lv_obj_set_style_text_font(d_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(d_lbl, lv_color_hex(SHELL_COLOR_MUTED), LV_PART_MAIN);
    lv_obj_align(d_lbl, LV_ALIGN_BOTTOM_MID, 0, -6);

    return view;
}

static void sync_dock_styles(void)
{
    for (int i = 0; i < (int)UI_APP_COUNT; i++) {
        bool active = (i == (int)s_active);
        if (s_tab_btns[i] != NULL) {
            lv_obj_set_style_bg_color(
                s_tab_btns[i],
                lv_color_hex(active ? SHELL_COLOR_ACTIVE : SHELL_COLOR_DOCK),
                LV_PART_MAIN);
        }
        if (s_tab_lbls[i] != NULL) {
            lv_obj_set_style_text_color(
                s_tab_lbls[i],
                lv_color_hex(active ? SHELL_COLOR_CYAN : SHELL_COLOR_MUTED),
                LV_PART_MAIN);
        }
        if (s_tab_bars[i] != NULL) {
            lv_obj_set_hidden(s_tab_bars[i], !active);
        }
    }
}

static void on_tab_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < (int)UI_APP_COUNT) {
        power_manager_notify_activity();
        ui_shell_switch_app((ui_app_id_t)idx);
    }
}

void ui_shell_init(lv_obj_t *parent)
{
    ui_fonts_init();

    /* 1. 初始化四个主应用视图 */
    ui_pet_init(parent);
    ui_clock_weather_init(parent);
    s_market_view = create_placeholder_view(
        parent,
        "股票行情",
        "即将上线",
        "默认标的：上证指数 SSE:000001");
    s_voice_view = create_placeholder_view(
        parent,
        "语音助手 小悦",
        "即将上线",
        "按住说话 · 待办 · 提醒 · 记事");

    /* 2. 底部四应用切换栏 (480x52) */
    lv_obj_t *dock = lv_obj_create(parent);
    lv_obj_set_scrollable(dock, false);
    lv_obj_set_size(dock, 480, SHELL_DOCK_H);
    lv_obj_set_pos(dock, 0, SHELL_DOCK_TOP);
    lv_obj_set_style_bg_color(dock, lv_color_hex(SHELL_COLOR_DOCK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(dock, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(dock, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(dock, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(dock, 0, LV_PART_MAIN);

    lv_obj_t *top_line = lv_obj_create(dock);
    lv_obj_remove_style_all(top_line);
    lv_obj_set_size(top_line, 480, 1);
    lv_obj_set_pos(top_line, 0, 0);
    lv_obj_set_style_bg_color(top_line, lv_color_hex(SHELL_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(top_line, LV_OPA_COVER, LV_PART_MAIN);

    for (int i = 0; i < (int)UI_APP_COUNT; i++) {
        lv_obj_t *btn = lv_button_create(dock);
        lv_obj_set_size(btn, SHELL_TAB_W, SHELL_DOCK_H - 1);
        lv_obj_set_pos(btn, i * SHELL_TAB_W, 1);
        lv_obj_set_style_radius(btn, 0, LV_PART_MAIN);
        lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN);
        lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);
        lv_obj_add_event_cb(btn, on_tab_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *bar = lv_obj_create(btn);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 48, 3);
        lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(SHELL_COLOR_RED), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(bar, 2, LV_PART_MAIN);

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, k_tab_titles[i]);
        lv_obj_set_style_text_font(lbl, ui_font_body_18(), LV_PART_MAIN);
        lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 1);

        s_tab_btns[i] = btn;
        s_tab_lbls[i] = lbl;
        s_tab_bars[i] = bar;
    }

    s_active = UI_APP_PET;
    ui_shell_switch_app(UI_APP_PET);
    ESP_LOGI(TAG, "四应用轻量 UI Shell 就绪");
}

void ui_shell_switch_app(ui_app_id_t app)
{
    if ((int)app < 0 || app >= UI_APP_COUNT) {
        return;
    }

    s_active = app;

    ui_pet_set_active(app == UI_APP_PET);
    ui_clock_weather_set_active(app == UI_APP_CLOCK_WEATHER);

    if (s_market_view != NULL) {
        lv_obj_set_hidden(s_market_view, app != UI_APP_MARKET);
    }
    if (s_voice_view != NULL) {
        lv_obj_set_hidden(s_voice_view, app != UI_APP_VOICE);
    }

    sync_dock_styles();
}

ui_app_id_t ui_shell_active_app(void)
{
    return s_active;
}
