#include "ui_settings.h"
#include <inttypes.h>
#include <stdio.h>
#include "esp_log.h"
#include "power_manager.h"
#include "ui_gesture.h"
#include "ui_hw_baseline.h"
#include "ui_shell.h"
#include "ui_wifi.h"
#include "wifi_manager.h"

static const char *TAG = "ui_settings";

#define SETTINGS_SLIDE_MS   200U

static const uint16_t k_timeout_options[] = {30U, 60U, 120U, 180U, 300U, 600U, 900U};
static const size_t k_timeout_count = sizeof(k_timeout_options) / sizeof(k_timeout_options[0]);

static lv_obj_t *s_overlay = NULL;
static lv_obj_t *s_list = NULL;
static lv_obj_t *s_brightness_label = NULL;
static lv_obj_t *s_brightness_slider = NULL;
static lv_obj_t *s_volume_label = NULL;
static lv_obj_t *s_volume_slider = NULL;
static lv_obj_t *s_mute_switch = NULL;
static lv_obj_t *s_timeout_dropdown = NULL;
static lv_obj_t *s_batt_label = NULL;
static lv_obj_t *s_runtime_label = NULL;
static lv_obj_t *s_wifi_label = NULL;
static bool s_syncing = false;
static bool s_open = false;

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

static lv_obj_t *create_section_card(lv_obj_t *parent, lv_coord_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_width(card, 436);
    lv_obj_set_height(card, h);
    lv_obj_set_style_radius(card, 12, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 14, LV_PART_MAIN);
    return card;
}

static uint16_t timeout_to_index(uint16_t sec)
{
    for (size_t i = 0; i < k_timeout_count; i++) {
        if (k_timeout_options[i] == sec) {
            return (uint16_t)i;
        }
    }
    return 1U; // 默认 1m (60s)
}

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
    if (s_brightness_label != NULL) {
        lv_label_set_text_fmt(s_brightness_label, "AMOLED Brightness: %" PRId32 "%%", val);
    }
    // 拖动过程仅实时调光，松手时再写入 NVS 保护 Flash 寿命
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
    if (s_volume_label != NULL) {
        lv_label_set_text_fmt(s_volume_label, "Speaker Volume: %" PRId32 "%%", val);
    }
    if (code == LV_EVENT_VALUE_CHANGED) {
        power_manager_set_volume((uint8_t)val, false);
    } else if (code == LV_EVENT_RELEASED) {
        power_manager_set_volume((uint8_t)val, true);
    }
}

static void on_mute_changed(lv_event_t *e)
{
    if (s_syncing || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool muted = lv_obj_has_state(s_mute_switch, LV_STATE_CHECKED);
    power_manager_set_mute(muted);
}

static void on_timeout_changed(lv_event_t *e)
{
    if (s_syncing || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    uint16_t idx = (uint16_t)lv_dropdown_get_selected(s_timeout_dropdown);
    if (idx < k_timeout_count) {
        power_manager_set_timeout_sec(k_timeout_options[idx]);
    }
}

static void on_screen_off_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "用户点击立即息屏测试");
        power_manager_enter_display_off();
    }
}

static void on_power_off_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "用户点击系统关机按钮");
        power_manager_request_shutdown();
    }
}

static void on_wifi_config_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ESP_LOGI(TAG, "打开 Wi-Fi 配置面板");
        ui_wifi_open();
    }
}

static void on_diagnostics_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_hw_baseline_show_diagnostics();
    }
}

void ui_settings_init(lv_obj_t *parent)
{
    if (s_overlay != NULL) {
        return;
    }

    s_overlay = lv_obj_create(parent);
    lv_obj_set_scrollable(s_overlay, false);
    lv_obj_set_size(s_overlay, 480, 480);
    lv_obj_set_pos(s_overlay, 0, 480);
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(0x0B162C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_overlay, true);
    s_open = false;

    // 顶部栏
    lv_obj_t *header = lv_obj_create(s_overlay);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_size(header, 480, 56);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(header, 0, LV_PART_MAIN);

    lv_obj_t *back_btn = lv_button_create(header);
    lv_obj_set_size(back_btn, 92, 38);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_radius(back_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(back_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn, on_back_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "SYSTEM SETTINGS");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 28, 0);

    // 可滚动设置列表
    lv_obj_t *list = lv_obj_create(s_overlay);
    s_list = list;
    lv_obj_set_size(list, 480, 424);
    lv_obj_set_pos(list, 0, 56);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_top(list, 12, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_left(list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_right(list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_row(list, 12, LV_PART_MAIN);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

    // 1. 屏幕亮度卡片
    lv_obj_t *br_card = create_section_card(list, 92);
    s_brightness_label = lv_label_create(br_card);
    lv_obj_set_style_text_font(s_brightness_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_brightness_label, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(s_brightness_label, LV_ALIGN_TOP_LEFT, 0, 0);

    s_brightness_slider = lv_slider_create(br_card);
    lv_slider_set_range(s_brightness_slider, 10, 100);
    lv_obj_set_size(s_brightness_slider, 396, 16);
    lv_obj_align(s_brightness_slider, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_set_style_bg_color(s_brightness_slider, lv_color_hex(0x22D3EE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_brightness_slider, lv_color_hex(0xF8FAFC), LV_PART_KNOB);
    lv_obj_add_event_cb(s_brightness_slider, on_brightness_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_brightness_changed, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_brightness_slider, on_slider_gesture_lock, LV_EVENT_PRESS_LOST, NULL);

    // 2. 音量与静音卡片
    lv_obj_t *vol_card = create_section_card(list, 132);
    s_volume_label = lv_label_create(vol_card);
    lv_obj_set_style_text_font(s_volume_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_volume_label, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(s_volume_label, LV_ALIGN_TOP_LEFT, 0, 0);

    s_volume_slider = lv_slider_create(vol_card);
    lv_slider_set_range(s_volume_slider, 0, 100);
    lv_obj_set_size(s_volume_slider, 396, 16);
    lv_obj_align(s_volume_slider, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_style_bg_color(s_volume_slider, lv_color_hex(0x22D3EE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_volume_slider, lv_color_hex(0xF8FAFC), LV_PART_KNOB);
    lv_obj_add_event_cb(s_volume_slider, on_volume_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_volume_changed, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_volume_slider, on_slider_gesture_lock, LV_EVENT_PRESS_LOST, NULL);

    lv_obj_t *mute_lbl = lv_label_create(vol_card);
    lv_label_set_text(mute_lbl, "Mute Audio Output");
    lv_obj_set_style_text_font(mute_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(mute_lbl, lv_color_hex(0xCBD5E1), LV_PART_MAIN);
    lv_obj_align(mute_lbl, LV_ALIGN_BOTTOM_LEFT, 0, -4);

    s_mute_switch = lv_switch_create(vol_card);
    lv_obj_set_size(s_mute_switch, 56, 30);
    lv_obj_align(s_mute_switch, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(s_mute_switch, lv_color_hex(0xD92B2B), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_mute_switch, on_mute_changed, LV_EVENT_VALUE_CHANGED, NULL);

    // 3. 自动息屏超时卡片
    lv_obj_t *to_card = create_section_card(list, 72);
    lv_obj_t *to_lbl = lv_label_create(to_card);
    lv_label_set_text(to_lbl, "Screen Timeout");
    lv_obj_set_style_text_font(to_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(to_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(to_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    s_timeout_dropdown = lv_dropdown_create(to_card);
    lv_dropdown_set_options(s_timeout_dropdown, "30s\n1m\n2m\n3m\n5m\n10m\n15m");
    lv_obj_set_width(s_timeout_dropdown, 128);
    lv_obj_align(s_timeout_dropdown, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(s_timeout_dropdown, on_timeout_changed, LV_EVENT_VALUE_CHANGED, NULL);

    // 4. 电池与剩余续航卡片
    lv_obj_t *bat_card = create_section_card(list, 94);
    s_batt_label = lv_label_create(bat_card);
    lv_label_set_text(s_batt_label, "Battery: --% | ---- mV");
    lv_obj_set_style_text_font(s_batt_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_batt_label, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(s_batt_label, LV_ALIGN_TOP_LEFT, 0, 0);

    s_runtime_label = lv_label_create(bat_card);
    lv_label_set_text(s_runtime_label, "Runtime: Estimating...");
    lv_obj_set_style_text_font(s_runtime_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_runtime_label, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_align(s_runtime_label, LV_ALIGN_BOTTOM_LEFT, 0, -4);

    // 5. 电源按键与息屏/关机控制卡片
    lv_obj_t *pwr_card = create_section_card(list, 108);
    lv_obj_t *off_btn = lv_button_create(pwr_card);
    lv_obj_set_size(off_btn, 196, 44);
    lv_obj_align(off_btn, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(off_btn, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_radius(off_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(off_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(off_btn, on_screen_off_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *off_lbl = lv_label_create(off_btn);
    lv_label_set_text(off_lbl, "Screen Off");
    lv_obj_set_style_text_font(off_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(off_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(off_lbl);

    lv_obj_t *pwr_off_btn = lv_button_create(pwr_card);
    lv_obj_set_size(pwr_off_btn, 196, 44);
    lv_obj_align(pwr_off_btn, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(pwr_off_btn, lv_color_hex(0xD92B2B), LV_PART_MAIN);
    lv_obj_set_style_radius(pwr_off_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(pwr_off_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(pwr_off_btn, on_power_off_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *pwr_off_lbl = lv_label_create(pwr_off_btn);
    lv_label_set_text(pwr_off_lbl, LV_SYMBOL_POWER " Power Off");
    lv_obj_set_style_text_font(pwr_off_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(pwr_off_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(pwr_off_lbl);

    lv_obj_t *wake_hint = lv_label_create(pwr_card);
    lv_label_set_text(wake_hint, "Wake: PWR/GPIO18 | Long PWR: Power Off");
    lv_obj_set_style_text_font(wake_hint, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(wake_hint, lv_color_hex(0x94A3B8), LV_PART_MAIN);
    lv_obj_align(wake_hint, LV_ALIGN_BOTTOM_LEFT, 0, -2);

    // 6. Wi-Fi 配置入口
    lv_obj_t *wifi_card = create_section_card(list, 96);
    lv_obj_t *wifi_title = lv_label_create(wifi_card);
    lv_label_set_text(wifi_title, LV_SYMBOL_WIFI " Wi-Fi");
    lv_obj_set_style_text_font(wifi_title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(wifi_title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(wifi_title, LV_ALIGN_TOP_LEFT, 0, 0);

    s_wifi_label = lv_label_create(wifi_card);
    lv_label_set_text(s_wifi_label, "Not configured");
    lv_obj_set_style_text_font(s_wifi_label, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_wifi_label, lv_color_hex(0x94A3B8), LV_PART_MAIN);
    lv_obj_set_width(s_wifi_label, 260);
    lv_label_set_long_mode(s_wifi_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(s_wifi_label, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    lv_obj_t *wifi_btn = lv_button_create(wifi_card);
    lv_obj_set_size(wifi_btn, 120, 40);
    lv_obj_align(wifi_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(wifi_btn, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_radius(wifi_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(wifi_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(wifi_btn, on_wifi_config_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *wifi_btn_lbl = lv_label_create(wifi_btn);
    lv_label_set_text(wifi_btn_lbl, "Configure");
    lv_obj_set_style_text_font(wifi_btn_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(wifi_btn_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(wifi_btn_lbl);

    // 7. 硬件诊断入口（原硬件基线读数迁至独立面板）
    lv_obj_t *diag_card = create_section_card(list, 72);
    lv_obj_t *diag_lbl = lv_label_create(diag_card);
    lv_label_set_text(diag_lbl, LV_SYMBOL_SETTINGS " Hardware Diagnostics");
    lv_obj_set_style_text_font(diag_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(diag_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *diag_btn = lv_button_create(diag_card);
    lv_obj_set_size(diag_btn, 120, 40);
    lv_obj_align(diag_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(diag_btn, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_radius(diag_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(diag_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(diag_btn, on_diagnostics_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *diag_btn_lbl = lv_label_create(diag_btn);
    lv_label_set_text(diag_btn_lbl, "Open");
    lv_obj_set_style_text_font(diag_btn_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_btn_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(diag_btn_lbl);

    ui_wifi_init(parent);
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
    lv_label_set_text_fmt(s_brightness_label, "AMOLED Brightness: %u%%", (unsigned)snap.brightness);

    lv_slider_set_value(s_volume_slider, snap.volume, LV_ANIM_OFF);
    lv_label_set_text_fmt(s_volume_label, "Speaker Volume: %u%%", (unsigned)snap.volume);

    lv_obj_set_state(s_mute_switch, LV_STATE_CHECKED, snap.muted);
    lv_dropdown_set_selected(s_timeout_dropdown, timeout_to_index(snap.screen_timeout_sec));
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

static void refresh_wifi_label(void)
{
    if (s_wifi_label == NULL) {
        return;
    }

    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);

    if (st.connected) {
        lv_label_set_text_fmt(s_wifi_label, "%s  |  %s", st.ssid, st.ip);
    } else if (st.ssid[0] != '\0') {
        lv_label_set_text_fmt(s_wifi_label, "%s  |  %s", wifi_manager_state_name(st.state), st.ssid);
    } else if (st.has_saved_config) {
        lv_label_set_text(s_wifi_label, wifi_manager_state_name(st.state));
    } else {
        lv_label_set_text(s_wifi_label, "Not configured");
    }
}

void ui_settings_refresh(const power_snapshot_t *snap)
{
    refresh_wifi_label();

    if (snap == NULL || s_batt_label == NULL || s_runtime_label == NULL) {
        return;
    }

    if (!snap->pmu.ready) {
        lv_label_set_text(s_batt_label, "Battery: PMU Not Ready");
        lv_label_set_text(s_runtime_label, "Runtime: Estimating...");
        return;
    }

    if (!snap->pmu.batt_connected) {
        lv_label_set_text_fmt(s_batt_label, "Battery: No Pack | VBUS: %umV", (unsigned)snap->pmu.vbus_mv);
    } else {
        const char *chg_str = snap->pmu.charging ? "CHG" : (snap->pmu.vbus_in ? "USB" : "BAT");
        lv_label_set_text_fmt(s_batt_label, "Battery: %d%% | %umV | %s",
                              snap->pmu.soc_percent, (unsigned)snap->pmu.batt_mv, chg_str);
    }

    if (snap->runtime_state == POWER_RUNTIME_CHARGING) {
        lv_label_set_text(s_runtime_label, "Runtime: Charging");
    } else if (snap->runtime_state == POWER_RUNTIME_VALID) {
        uint32_t hrs = snap->est_minutes / 60U;
        uint32_t mins = snap->est_minutes % 60U;
        lv_label_set_text_fmt(s_runtime_label, "Runtime: ~%" PRIu32 "h %" PRIu32 "m (est)", hrs, mins);
    } else {
        lv_label_set_text(s_runtime_label, "Runtime: Estimating...");
    }
}
