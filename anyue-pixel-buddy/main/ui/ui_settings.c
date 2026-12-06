/*
 * 系统设置全屏覆盖层与大触控二级子页（2.16 英寸 AMOLED 精修版）
 *
 * - 主设置页采用单列全宽 78px 滚动列表（32px SemiBold 标题 + 30/32px 实时值），彻底淘汰 2×2 卡片。
 * - 6 个全屏独立子页（屏幕亮度 / 声音与音量 / 电池与续航 / 自动息屏 7 档 / 天气城市 / 系统与诊断）：
 *   * 所有普通触控区 >= 64×64px，关键开关/滑条/按钮 >= 72px 高；
 *   * 滑条按住锁定全局手势防止误触发切页，松手写盘 NVS；
 *   * 全部 UI 文案使用 >= 22px 简体中文与数字字体。
 */

#include "ui_settings.h"
#include "api_portal.h"
#include "market_service.h"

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
#define TIMEOUT_OPT_COUNT 7
#define CITY_OPT_COUNT    POWER_CITY_PRESET_COUNT

typedef enum {
    SUBPAGE_NONE = 0,
    SUBPAGE_BRIGHTNESS,
    SUBPAGE_VOLUME,
    SUBPAGE_BATTERY,
    SUBPAGE_TIMEOUT,
    SUBPAGE_CITY,
    SUBPAGE_SYSINFO,
} settings_subpage_t;

static const uint16_t k_timeout_secs[TIMEOUT_OPT_COUNT] = {
    30U, 60U, 120U, 180U, 300U, 600U, 900U
};

static const char *const k_city_ids[CITY_OPT_COUNT] = {
    "guangzhou", "shenzhen", "beijing", "shanghai",
    "hangzhou",  "chengdu",  "wuhan",   "hongkong",
};

static lv_obj_t *s_overlay;
static lv_obj_t *s_list;

/* 主设置页右侧实时值标签 */
static lv_obj_t *s_wifi_val_lbl;
static lv_obj_t *s_bright_val_lbl;
static lv_obj_t *s_vol_val_lbl;
static lv_obj_t *s_batt_val_lbl;
static lv_obj_t *s_timeout_val_lbl;
static lv_obj_t *s_city_val_lbl;
static lv_obj_t *s_clock_val_lbl;
static lv_obj_t *s_stock_val_lbl;
static lv_obj_t *s_stock_overlay;
static lv_obj_t *s_stock_disp;
static char s_stock_input[8];

/* 6 个全屏子页容器 */
static lv_obj_t *s_subpages[7];
static settings_subpage_t s_active_subpage = SUBPAGE_NONE;

/* 亮度子页 */
static lv_obj_t *s_br_big_lbl;
static lv_obj_t *s_br_slider;

/* 音量子页 */
static lv_obj_t *s_vol_big_lbl;
static lv_obj_t *s_vol_slider;
static lv_obj_t *s_mute_switch;

/* 电池子页 */
static lv_obj_t *s_bat_soc_num_lbl;
static lv_obj_t *s_bat_soc_unit_lbl;
static lv_obj_t *s_bat_state_lbl;
static lv_obj_t *s_bat_runtime_lbl;
static lv_obj_t *s_bat_volt_lbl;

/* 自动息屏 & 城市选项行 */
static lv_obj_t *s_timeout_rows[TIMEOUT_OPT_COUNT];
static lv_obj_t *s_timeout_badges[TIMEOUT_OPT_COUNT];
static lv_obj_t *s_city_rows[CITY_OPT_COUNT];
static lv_obj_t *s_city_badges[CITY_OPT_COUNT];

/* 系统信息子页动态值 */
static lv_obj_t *s_sys_ip_lbl;
static lv_obj_t *s_sys_temp_lbl;

static bool s_syncing;
static bool s_open;
static power_snapshot_t s_last_snap;
static bool s_has_snap;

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

static void close_subpage(void)
{
    if (s_active_subpage != SUBPAGE_NONE && s_subpages[s_active_subpage] != NULL) {
        lv_obj_set_hidden(s_subpages[s_active_subpage], true);
    }
    s_active_subpage = SUBPAGE_NONE;
    ui_gesture_set_locked(false);
}

static void open_subpage(settings_subpage_t page)
{
    if (page <= SUBPAGE_NONE || page >= 7 || s_subpages[page] == NULL) {
        return;
    }
    close_subpage();
    s_active_subpage = page;
    lv_obj_set_hidden(s_subpages[page], false);
    lv_obj_move_foreground(s_subpages[page]);
    if (s_has_snap) {
        ui_settings_refresh(&s_last_snap);
    }
}

static int clamp_int(int val, int min_v, int max_v)
{
    if (val < min_v) return min_v;
    if (val > max_v) return max_v;
    return val;
}

static void sync_option_highlight(lv_obj_t **rows, lv_obj_t **badges, int count, int active_idx)
{
    for (int i = 0; i < count; i++) {
        bool sel = (i == active_idx);
        if (rows[i] != NULL) {
            lv_obj_set_style_bg_color(rows[i],
                                      lv_color_hex(sel ? 0x16343F : UI_THEME_COLOR_SURFACE),
                                      LV_PART_MAIN);
            lv_obj_set_style_border_color(rows[i],
                                          lv_color_hex(sel ? UI_THEME_COLOR_ACCENT_CYAN
                                                           : UI_THEME_COLOR_BORDER),
                                          LV_PART_MAIN);
            lv_obj_set_style_border_width(rows[i], sel ? 2 : 1, LV_PART_MAIN);
        }
        if (badges[i] != NULL) {
            lv_obj_set_hidden(badges[i], !sel);
        }
    }
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

static void on_main_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_settings_close();
    }
}

static void on_subpage_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        close_subpage();
    }
}

static void on_open_subpage_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int page = (int)(intptr_t)lv_event_get_user_data(e);
    open_subpage((settings_subpage_t)page);
}

static void on_wifi_row_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_wifi_open();
    }
}

static void apply_brightness_ui(int val)
{
    val = clamp_int(val, 10, 100);
    if (s_bright_val_lbl != NULL) {
        lv_label_set_text_fmt(s_bright_val_lbl, "%d%%", val);
    }
    if (s_br_big_lbl != NULL) {
        lv_label_set_text_fmt(s_br_big_lbl, "%d%%", val);
    }
    if (s_br_slider != NULL && lv_slider_get_value(s_br_slider) != val) {
        s_syncing = true;
        lv_slider_set_value(s_br_slider, val, LV_ANIM_OFF);
        s_syncing = false;
    }
}

static void on_brightness_changed(lv_event_t *e)
{
    if (s_syncing) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    int val = (int)lv_slider_get_value(s_br_slider);
    apply_brightness_ui(val);
    if (code == LV_EVENT_VALUE_CHANGED) {
        power_manager_set_brightness((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        power_manager_set_brightness((uint8_t)val, true);
    }
}

static void on_brightness_preset_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int mode = (int)(intptr_t)lv_event_get_user_data(e);
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    int next = (mode == 0) ? 50 : clamp_int((int)snap.brightness + mode, 10, 100);
    apply_brightness_ui(next);
    power_manager_set_brightness((uint8_t)next, true);
}

static void apply_volume_ui(int vol, bool muted)
{
    vol = clamp_int(vol, 0, 100);
    if (s_vol_val_lbl != NULL) {
        if (muted) {
            lv_label_set_text(s_vol_val_lbl, "已静音");
            lv_obj_set_style_text_color(s_vol_val_lbl, lv_color_hex(UI_THEME_COLOR_MARKET_RED), LV_PART_MAIN);
        } else {
            lv_label_set_text_fmt(s_vol_val_lbl, "%d%%", vol);
            lv_obj_set_style_text_color(s_vol_val_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
        }
    }
    if (s_vol_big_lbl != NULL) {
        if (muted) {
            lv_label_set_text(s_vol_big_lbl, "已静音");
            lv_obj_set_style_text_color(s_vol_big_lbl, lv_color_hex(UI_THEME_COLOR_MARKET_RED), LV_PART_MAIN);
        } else {
            lv_label_set_text_fmt(s_vol_big_lbl, "%d%%", vol);
            lv_obj_set_style_text_color(s_vol_big_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
        }
    }
    if (s_vol_slider != NULL && lv_slider_get_value(s_vol_slider) != vol) {
        s_syncing = true;
        lv_slider_set_value(s_vol_slider, vol, LV_ANIM_OFF);
        s_syncing = false;
    }
    if (s_mute_switch != NULL) {
        s_syncing = true;
        if (muted) {
            lv_obj_add_state(s_mute_switch, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(s_mute_switch, LV_STATE_CHECKED);
        }
        s_syncing = false;
    }
}

static void on_volume_changed(lv_event_t *e)
{
    if (s_syncing) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    int val = (int)lv_slider_get_value(s_vol_slider);
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    apply_volume_ui(val, snap.muted);
    if (code == LV_EVENT_VALUE_CHANGED) {
        power_manager_set_volume((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        power_manager_set_volume((uint8_t)val, true);
    }
}

static void on_mute_switch_changed(lv_event_t *e)
{
    if (s_syncing || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool muted = lv_obj_has_state(s_mute_switch, LV_STATE_CHECKED);
    (void)power_manager_set_mute(muted);
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    apply_volume_ui(snap.volume, muted);
}

static void on_volume_step_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
    int next = clamp_int((int)snap.volume + delta, 0, 100);
    apply_volume_ui(next, snap.muted);
    power_manager_set_volume((uint8_t)next, true);
}

static void on_timeout_option_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= TIMEOUT_OPT_COUNT) {
        return;
    }
    uint16_t sec = k_timeout_secs[idx];
    if (power_manager_set_timeout_sec(sec) == ESP_OK) {
        if (s_timeout_val_lbl != NULL) {
            lv_label_set_text(s_timeout_val_lbl, power_format_timeout_zh(sec));
        }
        sync_option_highlight(s_timeout_rows, s_timeout_badges, TIMEOUT_OPT_COUNT, idx);
    }
}

static void on_city_option_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= CITY_OPT_COUNT) {
        return;
    }
    const char *city_id = k_city_ids[idx];
    if (weather_service_set_city(city_id) == ESP_OK) {
        if (s_city_val_lbl != NULL) {
            lv_label_set_text(s_city_val_lbl, power_city_zh_name(city_id));
        }
        sync_option_highlight(s_city_rows, s_city_badges, CITY_OPT_COUNT, idx);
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
    lv_obj_set_style_pad_hor(card, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(card, 14, LV_PART_MAIN);
    return card;
}

static lv_obj_t *create_wide_action_btn(lv_obj_t *parent,
                                        int32_t w,
                                        int32_t h,
                                        uint32_t bg_hex,
                                        uint32_t border_hex,
                                        uint32_t txt_hex,
                                        const char *txt,
                                        lv_event_cb_t cb,
                                        void *user_data)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(border_hex), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 20, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(txt_hex), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

static void on_clock_format_clicked(lv_event_t *e)
{
    (void)e;
    app_settings_t cfg;
    settings_store_get(&cfg);
    bool next = !cfg.clock_24h;
    (void)settings_store_save_clock_24h(next);
    if (s_clock_val_lbl != NULL) {
        lv_label_set_text(s_clock_val_lbl, next ? "24 小时" : "12 小时");
    }
}

static void on_api_exit_clicked(lv_event_t *e)
{
    lv_obj_t *ov = (lv_obj_t *)lv_event_get_user_data(e);
    api_portal_stop();
    if (ov != NULL) {
        lv_obj_delete(ov);
    }
}

static void on_api_portal_clicked(lv_event_t *e)
{
    (void)e;
    if (api_portal_start() != ESP_OK) {
        return;
    }
    lv_obj_t *ov = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ov, 440, 300);
    lv_obj_center(ov);
    lv_obj_set_style_bg_color(ov, lv_color_hex(UI_THEME_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(ov, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(ov, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(ov, 24, LV_PART_MAIN);

    lv_obj_t *title = lv_label_create(ov);
    lv_label_set_text(title, "API 设置");
    lv_obj_set_style_text_font(title, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

    lv_obj_t *info = lv_label_create(ov);
    lv_label_set_text_fmt(info, "SSID: %s\nPASS: %s\nURL:  %s",
                          api_portal_ssid(), api_portal_password(), api_portal_url());
    lv_obj_set_style_text_font(info, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(info, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_align(info, LV_ALIGN_TOP_LEFT, 24, 64);

    lv_obj_t *btn = lv_button_create(ov);
    lv_obj_set_size(btn, 160, 56);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_set_style_bg_color(btn, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "退出");
    lv_obj_set_style_text_font(bl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, on_api_exit_clicked, LV_EVENT_CLICKED, ov);
}


static void stock_key_cb(lv_event_t *e)
{
    int key = (int)(intptr_t)lv_event_get_user_data(e);
    size_t len = strlen(s_stock_input);
    if (key >= 0 && key <= 9) {
        if (len < 6U) {
            s_stock_input[len] = (char)('0' + key);
            s_stock_input[len + 1U] = '\0';
        }
    } else if (key == 10) {
        s_stock_input[0] = '\0';
    } else if (key == 11) {
        if (strlen(s_stock_input) != 6U) {
            lv_label_set_text(s_stock_disp, "请输入6位");
            return;
        }
        const char *ex = NULL;
        char c = s_stock_input[0];
        if (c == '6') {
            ex = "SSE";
        } else if (c == '0' || c == '3') {
            ex = "SZSE";
        } else if (c == '8' || c == '4') {
            ex = "BSE";
        }
        if (ex == NULL) {
            lv_label_set_text(s_stock_disp, "不支持的代码");
            return;
        }
        char instrument[24];
        snprintf(instrument, sizeof(instrument), "%s:%s", ex, s_stock_input);
        if (settings_store_save_market_instrument(instrument) != ESP_OK) {
            lv_label_set_text(s_stock_disp, "保存失败");
            return;
        }
        if (s_stock_val_lbl != NULL) {
            lv_label_set_text(s_stock_val_lbl, s_stock_input);
        }
        market_service_request_refresh();
        if (s_stock_overlay != NULL) {
            lv_obj_delete(s_stock_overlay);
            s_stock_overlay = NULL;
        }
        return;
    }
    if (s_stock_disp != NULL) {
        lv_label_set_text(s_stock_disp, s_stock_input[0] ? s_stock_input : "------");
    }
}

static void stock_close_cb(lv_event_t *e)
{
    (void)e;
    if (s_stock_overlay != NULL) {
        lv_obj_delete(s_stock_overlay);
        s_stock_overlay = NULL;
    }
}

static void on_stock_code_clicked(lv_event_t *e)
{
    (void)e;
    if (s_stock_overlay != NULL) {
        return;
    }
    app_settings_t cfg;
    settings_store_get(&cfg);
    const char *colon = strchr(cfg.market_instrument, ':');
    const char *code = colon ? colon + 1 : cfg.market_instrument;
    if (strlen(code) == 6U) {
        memcpy(s_stock_input, code, 7U);
    } else {
        s_stock_input[0] = '\0';
    }

    s_stock_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_stock_overlay, 440, 430);
    lv_obj_center(s_stock_overlay);
    lv_obj_set_style_bg_color(s_stock_overlay, lv_color_hex(UI_THEME_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_stock_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_stock_overlay, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_stock_overlay, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(s_stock_overlay, 24, LV_PART_MAIN);

    lv_obj_t *title = lv_label_create(s_stock_overlay);
    lv_label_set_text(title, "股票代码");
    lv_obj_set_style_text_font(title, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);

    lv_obj_t *close_btn = lv_button_create(s_stock_overlay);
    lv_obj_set_size(close_btn, 48, 40);
    lv_obj_align(close_btn, LV_ALIGN_TOP_RIGHT, -8, 4);
    lv_obj_set_style_bg_color(close_btn, lv_color_hex(0x1D2A38), LV_PART_MAIN);
    lv_obj_add_event_cb(close_btn, stock_close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *close_lbl = lv_label_create(close_btn);
    lv_label_set_text(close_lbl, "×");
    lv_obj_set_style_text_font(close_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_center(close_lbl);

    s_stock_disp = lv_label_create(s_stock_overlay);
    lv_label_set_text(s_stock_disp, s_stock_input);
    lv_obj_set_style_text_font(s_stock_disp, ui_theme_font_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_stock_disp, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_stock_disp, LV_ALIGN_TOP_MID, 0, 46);

    static const char *keys[12] = {"1","2","3","4","5","6","7","8","9","清除","0","确定"};
    for (int i = 0; i < 12; i++) {
        lv_obj_t *btn = lv_button_create(s_stock_overlay);
        lv_obj_set_size(btn, 116, 62);
        int col = i % 3;
        int row = i / 3;
        lv_obj_set_pos(btn, 26 + col * 130, 118 + row * 72);
        lv_obj_set_style_bg_color(btn, lv_color_hex(i == 11 ? UI_THEME_COLOR_BRAND_RED : 0x1D2A38), LV_PART_MAIN);
        lv_obj_set_style_radius(btn, 14, LV_PART_MAIN);
        int key = (i == 9) ? 10 : (i == 11) ? 11 : (i == 10) ? 0 : (i + 1);
        lv_obj_add_event_cb(btn, stock_key_cb, LV_EVENT_CLICKED, (void *)(intptr_t)key);
        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, keys[i]);
        lv_obj_set_style_text_font(lbl, ui_theme_font_label(), LV_PART_MAIN);
        lv_obj_center(lbl);
    }
}

static lv_obj_t *create_main_setting_row(lv_obj_t *parent,
                                         const char *title_txt,
                                         const char *init_val_txt,
                                         uint32_t val_hex,
                                         lv_event_cb_t cb,
                                         void *user_data,
                                         lv_obj_t **out_val_lbl)
{
    lv_obj_t *row = lv_button_create(parent);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_size(row, 440, 80);
    lv_obj_set_style_bg_color(row, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(row, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(row, 20, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(row, 20, LV_PART_MAIN);
    lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *title = lv_label_create(row);
    lv_label_set_text(title, title_txt);
    lv_obj_set_style_text_font(title, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *val = lv_label_create(row);
    lv_label_set_text(val, init_val_txt);
    lv_obj_set_style_text_font(val, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(val, lv_color_hex(val_hex), LV_PART_MAIN);
    lv_obj_set_width(val, 210);
    lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
    lv_obj_align(val, LV_ALIGN_RIGHT_MID, 0, 0);

    if (out_val_lbl != NULL) {
        *out_val_lbl = val;
    }
    return row;
}

static lv_obj_t *create_subpage_shell(lv_obj_t *parent,
                                      settings_subpage_t id,
                                      const char *title_txt)
{
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_scrollable(page, false);
    lv_obj_set_size(page, 480, 480);
    lv_obj_set_pos(page, 0, 0);
    lv_obj_set_style_bg_color(page, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(page, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(page, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(page, 0, LV_PART_MAIN);
    lv_obj_set_hidden(page, true);
    s_subpages[id] = page;

    lv_obj_t *header = lv_obj_create(page);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_size(header, 480, 84);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(header, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);

    lv_obj_t *back_btn = lv_button_create(header);
    lv_obj_set_size(back_btn, 96, 58);
    lv_obj_set_ext_click_area(back_btn, 8);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 24, 4);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x192736), LV_PART_MAIN);
    lv_obj_set_style_border_width(back_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(0x2B4056), LV_PART_MAIN);
    lv_obj_set_style_radius(back_btn, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(back_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn, on_subpage_back_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, "返回");
    lv_obj_set_style_text_font(back_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, title_txt);
    lv_obj_set_style_text_font(title, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 4);

    return page;
}

static lv_obj_t *create_large_touch_slider(lv_obj_t *parent,
                                           int32_t min_v,
                                           int32_t max_v,
                                           lv_event_cb_t change_cb)
{
    lv_obj_t *slider = lv_slider_create(parent);
    lv_slider_set_range(slider, min_v, max_v);
    lv_obj_set_size(slider, 400, 32);
    lv_obj_set_ext_click_area(slider, 24);
    lv_obj_set_style_radius(slider, 16, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, 16, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0x233344), LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_set_style_border_width(slider, 2, LV_PART_KNOB);
    lv_obj_set_style_border_color(slider, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 2, LV_PART_KNOB);
    lv_obj_add_event_cb(slider, change_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, change_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(slider, on_slider_gesture_lock, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(slider, on_slider_gesture_lock, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(slider, on_slider_gesture_lock, LV_EVENT_PRESS_LOST, NULL);
    return slider;
}

static void build_brightness_subpage(lv_obj_t *parent)
{
    lv_obj_t *page = create_subpage_shell(parent, SUBPAGE_BRIGHTNESS, "屏幕亮度");

    s_br_big_lbl = lv_label_create(page);
    lv_label_set_text(s_br_big_lbl, "65%");
    lv_obj_set_style_text_font(s_br_big_lbl, ui_theme_font_num_56(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_br_big_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_br_big_lbl, LV_ALIGN_TOP_MID, 0, 96);

    lv_obj_t *hint = lv_label_create(page);
    lv_label_set_text(hint, "拖动或点按调节亮度");
    lv_obj_set_style_text_font(hint, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(hint, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 168);

    lv_obj_t *box = create_card(page, 440, 88, 22);
    lv_obj_set_pos(box, 20, 214);
    s_br_slider = create_large_touch_slider(box, 10, 100, on_brightness_changed);
    lv_obj_center(s_br_slider);

    lv_obj_t *row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_size(row, 440, 80);
    lv_obj_set_pos(row, 20, 336);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_wide_action_btn(row, 138, 80, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "-15%",
                           on_brightness_preset_clicked, (void *)(intptr_t)-15);
    create_wide_action_btn(row, 138, 80, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "50%",
                           on_brightness_preset_clicked, (void *)(intptr_t)0);
    create_wide_action_btn(row, 138, 80, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "+15%",
                           on_brightness_preset_clicked, (void *)(intptr_t)15);
}

static void build_volume_subpage(lv_obj_t *parent)
{
    lv_obj_t *page = create_subpage_shell(parent, SUBPAGE_VOLUME, "声音与音量");

    s_vol_big_lbl = lv_label_create(page);
    lv_label_set_text(s_vol_big_lbl, "60%");
    lv_obj_set_style_text_font(s_vol_big_lbl, ui_theme_font_num_56(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_vol_big_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_vol_big_lbl, LV_ALIGN_TOP_MID, 0, 94);

    lv_obj_t *box = create_card(page, 440, 84, 22);
    lv_obj_set_pos(box, 20, 172);
    s_vol_slider = create_large_touch_slider(box, 0, 100, on_volume_changed);
    lv_obj_center(s_vol_slider);

    lv_obj_t *mute_card = create_card(page, 440, 80, 20);
    lv_obj_set_pos(mute_card, 20, 274);

    lv_obj_t *mute_lbl = lv_label_create(mute_card);
    lv_label_set_text(mute_lbl, "静音模式");
    lv_obj_set_style_text_font(mute_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(mute_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(mute_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    s_mute_switch = lv_switch_create(mute_card);
    lv_obj_set_size(s_mute_switch, 76, 44);
    lv_obj_set_ext_click_area(s_mute_switch, 14);
    lv_obj_align(s_mute_switch, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_mute_switch, lv_color_hex(0x283848), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_mute_switch, lv_color_hex(UI_THEME_COLOR_BRAND_RED),
                              LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_mute_switch, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_add_event_cb(s_mute_switch, on_mute_switch_changed, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_size(row, 440, 76);
    lv_obj_set_pos(row, 20, 372);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_wide_action_btn(row, 212, 76, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "音量 -",
                           on_volume_step_clicked, (void *)(intptr_t)-15);
    create_wide_action_btn(row, 212, 76, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "音量 +",
                           on_volume_step_clicked, (void *)(intptr_t)15);
}

static void build_battery_subpage(lv_obj_t *parent)
{
    lv_obj_t *page = create_subpage_shell(parent, SUBPAGE_BATTERY, "电池与续航");

    lv_obj_t *hero = create_card(page, 440, 148, 24);
    lv_obj_set_pos(hero, 20, 90);

    lv_obj_t *soc_row = lv_obj_create(hero);
    lv_obj_remove_style_all(soc_row);
    lv_obj_set_scrollable(soc_row, false);
    lv_obj_set_size(soc_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(soc_row, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_flex_flow(soc_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(soc_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(soc_row, 4, LV_PART_MAIN);

    s_bat_soc_num_lbl = lv_label_create(soc_row);
    lv_label_set_text(s_bat_soc_num_lbl, "--");
    lv_obj_set_style_text_font(s_bat_soc_num_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bat_soc_num_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_MINT), LV_PART_MAIN);

    s_bat_soc_unit_lbl = lv_label_create(soc_row);
    lv_label_set_text(s_bat_soc_unit_lbl, "%");
    lv_obj_set_style_text_font(s_bat_soc_unit_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bat_soc_unit_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_MINT), LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_bat_soc_unit_lbl, 10, LV_PART_MAIN);

    s_bat_state_lbl = lv_label_create(hero);
    lv_label_set_text(s_bat_state_lbl, "检测中");
    lv_obj_set_style_text_font(s_bat_state_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bat_state_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_align(s_bat_state_lbl, LV_ALIGN_RIGHT_MID, 0, 0);

    lv_obj_t *rt_card = create_card(page, 440, 100, 22);
    lv_obj_set_pos(rt_card, 20, 256);

    lv_obj_t *rt_cap = lv_label_create(rt_card);
    lv_label_set_text(rt_cap, "预计剩余续航（估算）");
    lv_obj_set_style_text_font(rt_cap, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(rt_cap, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_align(rt_cap, LV_ALIGN_TOP_LEFT, 0, 0);

    s_bat_runtime_lbl = lv_label_create(rt_card);
    lv_label_set_text(s_bat_runtime_lbl, "续航估算中");
    lv_obj_set_style_text_font(s_bat_runtime_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bat_runtime_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(s_bat_runtime_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    lv_obj_t *v_card = create_card(page, 440, 78, 20);
    lv_obj_set_pos(v_card, 20, 374);

    lv_obj_t *v_cap = lv_label_create(v_card);
    lv_label_set_text(v_cap, "电池电压");
    lv_obj_set_style_text_font(v_cap, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(v_cap, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_align(v_cap, LV_ALIGN_LEFT_MID, 0, 0);

    s_bat_volt_lbl = lv_label_create(v_card);
    lv_label_set_text(s_bat_volt_lbl, "-- V");
    lv_obj_set_style_text_font(s_bat_volt_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bat_volt_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_bat_volt_lbl, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void build_option_list_subpage(lv_obj_t *parent,
                                      settings_subpage_t id,
                                      const char *title_txt,
                                      int count,
                                      const char *(*label_fn)(int idx),
                                      lv_event_cb_t click_cb,
                                      lv_obj_t **out_rows,
                                      lv_obj_t **out_badges)
{
    lv_obj_t *page = create_subpage_shell(parent, id, title_txt);

    lv_obj_t *list = lv_obj_create(page);
    lv_obj_set_size(list, 480, 396);
    lv_obj_set_pos(list, 0, 84);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_top(list, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list, 24, LV_PART_MAIN);
    lv_obj_set_style_pad_row(list, 16, LV_PART_MAIN);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

    for (int i = 0; i < count; i++) {
        lv_obj_t *row = lv_button_create(list);
        lv_obj_set_size(row, 440, 76);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
        lv_obj_set_style_radius(row, 20, LV_PART_MAIN);
        lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_hor(row, 22, LV_PART_MAIN);
        lv_obj_add_event_cb(row, click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *lbl = lv_label_create(row);
        lv_label_set_text(lbl, label_fn(i));
        lv_obj_set_style_text_font(lbl, ui_theme_font_label(), LV_PART_MAIN);
        lv_obj_set_style_text_color(lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *badge = lv_label_create(row);
        lv_label_set_text(badge, "当前");
        lv_obj_set_style_text_font(badge, ui_theme_font_body(), LV_PART_MAIN);
        lv_obj_set_style_text_color(badge, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
        lv_obj_align(badge, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_hidden(badge, true);

        out_rows[i] = row;
        out_badges[i] = badge;
    }
}

static const char *timeout_opt_label(int idx)
{
    return power_format_timeout_zh(k_timeout_secs[idx]);
}

static const char *city_opt_label(int idx)
{
    return power_city_zh_name(k_city_ids[idx]);
}

static void add_sysinfo_row(lv_obj_t *list, const char *cap, const char *val, lv_obj_t **out_val)
{
    lv_obj_t *card = create_card(list, 440, 74, 18);
    lv_obj_t *c_lbl = lv_label_create(card);
    lv_label_set_text(c_lbl, cap);
    lv_obj_set_style_text_font(c_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(c_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_align(c_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *v_lbl = lv_label_create(card);
    lv_label_set_text(v_lbl, val);
    lv_obj_set_style_text_font(v_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(v_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_width(v_lbl, 220);
    lv_obj_set_style_text_align(v_lbl, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(v_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(v_lbl, LV_ALIGN_RIGHT_MID, 0, 0);
    if (out_val != NULL) {
        *out_val = v_lbl;
    }
}

static void build_sysinfo_subpage(lv_obj_t *parent)
{
    lv_obj_t *page = create_subpage_shell(parent, SUBPAGE_SYSINFO, "系统与诊断");

    lv_obj_t *list = lv_obj_create(page);
    lv_obj_set_size(list, 480, 396);
    lv_obj_set_pos(list, 0, 84);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_top(list, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list, 24, LV_PART_MAIN);
    lv_obj_set_style_pad_row(list, 12, LV_PART_MAIN);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

    add_sysinfo_row(list, "设备名称", "笑虾虾 Buddy", NULL);
    add_sysinfo_row(list, "屏幕规格", "480×480 AMOLED", NULL);
    add_sysinfo_row(list, "系统框架", "IDF 6.0 / LVGL 9.6", NULL);
    add_sysinfo_row(list, "无线地址", "未连接", &s_sys_ip_lbl);
    add_sysinfo_row(list, "硬件温度", "--", &s_sys_temp_lbl);

    create_wide_action_btn(list, 440, 80, 0x1A3442, UI_THEME_COLOR_ACCENT_CYAN,
                           UI_THEME_COLOR_TEXT_PRIMARY, "打开硬件与字体诊断",
                           on_diagnostics_clicked, NULL);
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

    /* 顶部栏：安全圆角边距 96×58 返回键 + 绝对居中 36px 标题 */
    lv_obj_t *header = lv_obj_create(s_overlay);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_size(header, 480, 84);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(header, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);

    lv_obj_t *back_btn = lv_button_create(header);
    lv_obj_set_size(back_btn, 96, 58);
    lv_obj_set_ext_click_area(back_btn, 8);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 24, 4);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x192736), LV_PART_MAIN);
    lv_obj_set_style_border_width(back_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(0x2B4056), LV_PART_MAIN);
    lv_obj_set_style_radius(back_btn, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(back_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn, on_main_back_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, "返回");
    lv_obj_set_style_text_font(back_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "系统设置");
    lv_obj_set_style_text_font(title, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 4);

    /* 单列大行滚动设置列表：首屏完整呈现 4 项，无底边半行裁字 */
    s_list = lv_obj_create(s_overlay);
    lv_obj_set_size(s_list, 480, 396);
    lv_obj_set_pos(s_list, 0, 84);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_list, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_list, 28, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_list, 18, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);

    create_main_setting_row(s_list, "无线网络", "未连接", UI_THEME_COLOR_TEXT_MUTED,
                            on_wifi_row_clicked, NULL, &s_wifi_val_lbl);
    create_main_setting_row(s_list, "屏幕亮度", "65%", UI_THEME_COLOR_ACCENT_CYAN,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_BRIGHTNESS,
                            &s_bright_val_lbl);
    create_main_setting_row(s_list, "声音与音量", "60%", UI_THEME_COLOR_ACCENT_CYAN,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_VOLUME,
                            &s_vol_val_lbl);
    create_main_setting_row(s_list, "电池与续航", "检测中", UI_THEME_COLOR_ACCENT_MINT,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_BATTERY,
                            &s_batt_val_lbl);
    create_main_setting_row(s_list, "自动息屏", "1分钟", UI_THEME_COLOR_AMBER,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_TIMEOUT,
                            &s_timeout_val_lbl);
    create_main_setting_row(s_list, "天气城市", "广州", UI_THEME_COLOR_ACCENT_CYAN,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_CITY,
                            &s_city_val_lbl);
    create_main_setting_row(s_list, "股票代码", "000001", UI_THEME_COLOR_ACCENT_CYAN,
                            on_stock_code_clicked, NULL, &s_stock_val_lbl);
    create_main_setting_row(s_list, "时间制式", "24 小时", UI_THEME_COLOR_ACCENT_CYAN,
                            on_clock_format_clicked, NULL, &s_clock_val_lbl);
    create_main_setting_row(s_list, "API 设置", "配置", UI_THEME_COLOR_ACCENT_CYAN,
                            on_api_portal_clicked, NULL, NULL);
    create_main_setting_row(s_list, "系统与诊断", "查看", UI_THEME_COLOR_TEXT_MUTED,
                            on_open_subpage_clicked, (void *)(intptr_t)SUBPAGE_SYSINFO,
                            NULL);

    lv_obj_t *row_pwr = lv_obj_create(s_list);
    lv_obj_remove_style_all(row_pwr);
    lv_obj_set_scrollable(row_pwr, false);
    lv_obj_set_size(row_pwr, 440, 80);
    lv_obj_set_flex_flow(row_pwr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_pwr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_wide_action_btn(row_pwr, 212, 80, 0x192736, 0x2F455C,
                           UI_THEME_COLOR_TEXT_PRIMARY, "立即息屏",
                           on_screen_off_clicked, NULL);
    create_wide_action_btn(row_pwr, 212, 80, 0x4A171C, UI_THEME_COLOR_BRAND_RED,
                           0xFFD6D8, "系统关机",
                           on_power_off_clicked, NULL);

    /* 构造 6 个全屏子页（挂载于 s_overlay 之上，或作为 parent 顶层覆盖） */
    build_brightness_subpage(s_overlay);
    build_volume_subpage(s_overlay);
    build_battery_subpage(s_overlay);
    build_option_list_subpage(s_overlay, SUBPAGE_TIMEOUT, "自动息屏",
                              TIMEOUT_OPT_COUNT, timeout_opt_label,
                              on_timeout_option_clicked, s_timeout_rows, s_timeout_badges);
    build_option_list_subpage(s_overlay, SUBPAGE_CITY, "天气城市",
                              CITY_OPT_COUNT, city_opt_label,
                              on_city_option_clicked, s_city_rows, s_city_badges);
    build_sysinfo_subpage(s_overlay);

    ui_wifi_init(parent);
    ESP_LOGI(TAG, "2.16寸大触控系统设置层（主列表 + 6 子页）已创建");
}

void ui_settings_open(void)
{
    if (s_overlay == NULL) {
        return;
    }

    close_subpage();

    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);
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

    close_subpage();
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

bool ui_settings_has_subpage_open(void)
{
    return s_open && (s_active_subpage != SUBPAGE_NONE);
}

bool ui_settings_is_at_top(void)
{
    if (s_active_subpage != SUBPAGE_NONE) {
        return false;
    }
    if (s_list == NULL) {
        return true;
    }
    return lv_obj_get_scroll_y(s_list) <= 2;
}

void ui_settings_refresh(const power_snapshot_t *snap)
{
    if (snap != NULL) {
        s_last_snap = *snap;
        s_has_snap = true;
    }

    /* 1. 无线网络 & 城市实时状态 */
    wifi_mgr_status_t wst;
    wifi_manager_get_status(&wst);
    if (s_wifi_val_lbl != NULL) {
        if (!wst.enabled) {
            lv_label_set_text(s_wifi_val_lbl, "已关闭");
            lv_obj_set_style_text_color(s_wifi_val_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        } else if (wst.connected) {
            lv_label_set_text(s_wifi_val_lbl, wst.ssid);
            lv_obj_set_style_text_color(s_wifi_val_lbl, lv_color_hex(UI_THEME_COLOR_MARKET_GREEN), LV_PART_MAIN);
        } else if (wst.ssid[0] != '\0') {
            lv_label_set_text_fmt(s_wifi_val_lbl, "%s", wifi_manager_state_name(wst.state));
            lv_obj_set_style_text_color(s_wifi_val_lbl, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
        } else {
            lv_label_set_text(s_wifi_val_lbl, "未配置");
            lv_obj_set_style_text_color(s_wifi_val_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        }
    }

    app_settings_t cfg;
    settings_store_get(&cfg);
    if (s_city_val_lbl != NULL) {
        lv_label_set_text(s_city_val_lbl, power_city_zh_name(cfg.weather_city_id));
    }
    if (s_clock_val_lbl != NULL) {
        lv_label_set_text(s_clock_val_lbl, cfg.clock_24h ? "24 小时" : "12 小时");
    }
    if (s_stock_val_lbl != NULL) {
        const char *colon = strchr(cfg.market_instrument, ':');
        lv_label_set_text(s_stock_val_lbl, colon ? colon + 1 : cfg.market_instrument);
    }
    int city_idx = 0;
    for (int i = 0; i < CITY_OPT_COUNT; i++) {
        if (strcmp(k_city_ids[i], cfg.weather_city_id) == 0) {
            city_idx = i;
            break;
        }
    }
    sync_option_highlight(s_city_rows, s_city_badges, CITY_OPT_COUNT, city_idx);

    if (snap == NULL) {
        return;
    }

    /* 2. 亮度 / 音量 / 静音 */
    apply_brightness_ui(snap->brightness);
    apply_volume_ui(snap->volume, snap->muted);

    /* 3. 自动息屏 */
    if (s_timeout_val_lbl != NULL) {
        lv_label_set_text(s_timeout_val_lbl, power_format_timeout_zh(snap->screen_timeout_sec));
    }
    int to_idx = 1;
    for (int i = 0; i < TIMEOUT_OPT_COUNT; i++) {
        if (k_timeout_secs[i] == snap->screen_timeout_sec) {
            to_idx = i;
            break;
        }
    }
    sync_option_highlight(s_timeout_rows, s_timeout_badges, TIMEOUT_OPT_COUNT, to_idx);

    /* 4. 电池与续航（主行 + 电池详情页） */
    char batt_buf[32] = {0};
    power_format_battery_zh(snap->pmu.ready, snap->pmu.batt_connected,
                            snap->pmu.soc_percent, snap->pmu.charging,
                            snap->pmu.vbus_in, batt_buf, sizeof(batt_buf));
    if (s_batt_val_lbl != NULL) {
        lv_label_set_text(s_batt_val_lbl, batt_buf);
    }

    if (s_bat_soc_num_lbl != NULL && s_bat_soc_unit_lbl != NULL && s_bat_state_lbl != NULL) {
        if (!snap->pmu.ready) {
            lv_obj_set_style_text_font(s_bat_soc_num_lbl, ui_theme_font_num_56(), LV_PART_MAIN);
            lv_label_set_text(s_bat_soc_num_lbl, "检测中");
            lv_label_set_text(s_bat_soc_unit_lbl, "");
            lv_label_set_text(s_bat_state_lbl, "");
        } else if (!snap->pmu.batt_connected) {
            lv_obj_set_style_text_font(s_bat_soc_num_lbl, ui_theme_font_num_56(), LV_PART_MAIN);
            lv_label_set_text(s_bat_soc_num_lbl, "外接供电");
            lv_label_set_text(s_bat_soc_unit_lbl, "");
            lv_label_set_text(s_bat_state_lbl, "无电池");
        } else {
            int soc = clamp_int(snap->pmu.soc_percent, 0, 100);
            lv_obj_set_style_text_font(s_bat_soc_num_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
            lv_label_set_text_fmt(s_bat_soc_num_lbl, "%d", soc);
            lv_label_set_text(s_bat_soc_unit_lbl, "%");
            if (snap->pmu.charging) {
                lv_label_set_text(s_bat_state_lbl, "充电中");
                lv_obj_set_style_text_color(s_bat_state_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_MINT), LV_PART_MAIN);
            } else if (snap->pmu.vbus_in && soc >= 98) {
                lv_label_set_text(s_bat_state_lbl, "已充满");
                lv_obj_set_style_text_color(s_bat_state_lbl, lv_color_hex(UI_THEME_COLOR_MARKET_GREEN), LV_PART_MAIN);
            } else if (snap->pmu.vbus_in) {
                lv_label_set_text(s_bat_state_lbl, "供电中");
                lv_obj_set_style_text_color(s_bat_state_lbl, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
            } else {
                lv_label_set_text(s_bat_state_lbl, "使用电池");
                lv_obj_set_style_text_color(s_bat_state_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
            }
        }
    }

    if (s_bat_runtime_lbl != NULL) {
        char rt_buf[32] = {0};
        power_format_runtime_zh(snap->pmu.ready, snap->pmu.batt_connected,
                                (int)snap->runtime_state, snap->est_minutes,
                                rt_buf, sizeof(rt_buf));
        lv_label_set_text(s_bat_runtime_lbl, rt_buf);
    }

    if (s_bat_volt_lbl != NULL) {
        if (snap->pmu.ready && snap->pmu.batt_connected && snap->pmu.batt_mv > 0) {
            uint16_t mv = snap->pmu.batt_mv;
            lv_label_set_text_fmt(s_bat_volt_lbl, "%u.%02u V",
                                  (unsigned)(mv / 1000U), (unsigned)((mv % 1000U) / 10U));
        } else if (snap->pmu.ready && snap->pmu.vbus_mv > 0) {
            uint16_t mv = snap->pmu.vbus_mv;
            lv_label_set_text_fmt(s_bat_volt_lbl, "%u.%02u V",
                                  (unsigned)(mv / 1000U), (unsigned)((mv % 1000U) / 10U));
        } else {
            lv_label_set_text(s_bat_volt_lbl, "-- V");
        }
    }

    /* 5. 系统信息实时 IP 与温度 */
    if (s_sys_ip_lbl != NULL) {
        lv_label_set_text(s_sys_ip_lbl, wst.connected ? wst.ip : "未连接");
    }
    if (s_sys_temp_lbl != NULL) {
        if (snap->pmu.ready) {
            lv_label_set_text_fmt(s_sys_temp_lbl, "%.1f °C", (double)snap->pmu.temp_c);
        } else {
            lv_label_set_text(s_sys_temp_lbl, "--");
        }
    }
}
