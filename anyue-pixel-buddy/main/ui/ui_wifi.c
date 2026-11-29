/*
 * Wi-Fi 配置面板
 *
 * 界面任务只做三件事：投递命令、读取快照、绘制列表；
 * 扫描与连接全部由 wifi_manager 的后台 worker 完成，界面不会被阻塞。
 */

#include "ui_wifi.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "wifi_manager.h"

static const char *TAG = "ui_wifi";

#define UI_WIFI_CARD_W      436
#define UI_WIFI_REFRESH_MS  500

static lv_obj_t *s_overlay;
static lv_obj_t *s_state_label;
static lv_obj_t *s_link_label;
static lv_obj_t *s_list;
static lv_obj_t *s_scan_btn;
static lv_obj_t *s_pass_overlay;
static lv_obj_t *s_pass_title;
static lv_obj_t *s_pass_ta;
static lv_timer_t *s_timer;

static char s_selected_ssid[WIFI_MGR_SSID_MAX];
static wifi_mgr_ap_t s_scan_cache[WIFI_MGR_AP_MAX];
static int s_scan_count;
static bool s_rebuild_pending;
static bool s_scan_seen;   /* 本轮扫描是否已观测到 SCANNING，避免命令尚未执行就误判完成 */

/* ------------------------------------------------------------------ */
/* 通用控件                                                            */
/* ------------------------------------------------------------------ */

static lv_obj_t *create_action_button(lv_obj_t *parent, const char *text, uint32_t color,
                                      lv_event_cb_t cb, lv_coord_t w, lv_coord_t h)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    }

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

/* ------------------------------------------------------------------ */
/* 事件                                                                */
/* ------------------------------------------------------------------ */

static void on_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_wifi_close();
    }
}

static void on_scan_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (wifi_manager_scan_start() == ESP_OK) {
        s_rebuild_pending = true;
        s_scan_seen = false;
        ESP_LOGI(TAG, "用户发起扫描");
    }
}

static void on_disconnect_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        (void)wifi_manager_disconnect();
    }
}

static void on_forget_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        (void)wifi_manager_forget();
    }
}

static void hide_password_dialog(void)
{
    if (s_pass_overlay != NULL) {
        lv_obj_set_hidden(s_pass_overlay, true);
    }
}

static void on_password_cancel(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CANCEL || code == LV_EVENT_CLICKED) {
        hide_password_dialog();
    }
}

static void on_password_ready(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_READY) {
        return;
    }

    const char *pass = lv_textarea_get_text(s_pass_ta);
    esp_err_t err = wifi_manager_connect(s_selected_ssid, (pass != NULL) ? pass : "");
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "提交连接请求：%s", s_selected_ssid);
    } else {
        ESP_LOGW(TAG, "提交连接请求失败: %s", esp_err_to_name(err));
    }

    lv_textarea_set_text(s_pass_ta, "");
    hide_password_dialog();
}

static void on_ap_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }

    int index = (int)(intptr_t)lv_event_get_user_data(e);
    if (index < 0 || index >= s_scan_count) {
        return;
    }

    snprintf(s_selected_ssid, sizeof(s_selected_ssid), "%s", s_scan_cache[index].ssid);

    if (!s_scan_cache[index].secure) {
        /* 开放网络直接连接 */
        (void)wifi_manager_connect(s_selected_ssid, "");
        return;
    }

    lv_label_set_text_fmt(s_pass_title, "%s", s_selected_ssid);
    lv_textarea_set_text(s_pass_ta, "");
    lv_obj_set_hidden(s_pass_overlay, false);
}

/* ------------------------------------------------------------------ */
/* 列表与状态刷新                                                      */
/* ------------------------------------------------------------------ */

static void rebuild_list(void)
{
    if (s_list == NULL) {
        return;
    }

    lv_obj_clean(s_list);
    s_scan_count = wifi_manager_scan_results(s_scan_cache, WIFI_MGR_AP_MAX);

    if (s_scan_count == 0) {
        lv_obj_t *empty = lv_label_create(s_list);
        lv_label_set_text(empty, "No networks found. Tap Scan.");
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_16, LV_PART_MAIN);
        lv_obj_set_style_text_color(empty, lv_color_hex(0x94A3B8), LV_PART_MAIN);
        return;
    }

    for (int i = 0; i < s_scan_count; i++) {
        lv_obj_t *row = lv_button_create(s_list);
        lv_obj_set_size(row, UI_WIFI_CARD_W, 52);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x111F3D), LV_PART_MAIN);
        lv_obj_set_style_radius(row, 10, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(row, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
        lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_left(row, 14, LV_PART_MAIN);
        lv_obj_set_style_pad_right(row, 14, LV_PART_MAIN);
        lv_obj_add_event_cb(row, on_ap_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text_fmt(name, "%s%s", s_scan_cache[i].ssid,
                              s_scan_cache[i].secure ? "  *" : "");
        lv_obj_set_style_text_font(name, &lv_font_montserrat_16, LV_PART_MAIN);
        lv_obj_set_style_text_color(name, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *rssi = lv_label_create(row);
        lv_label_set_text_fmt(rssi, "%d dBm", s_scan_cache[i].rssi);
        lv_obj_set_style_text_font(rssi, &lv_font_montserrat_12, LV_PART_MAIN);
        lv_obj_set_style_text_color(rssi, lv_color_hex(0x94A3B8), LV_PART_MAIN);
        lv_obj_align(rssi, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void refresh_cb(lv_timer_t *timer)
{
    (void)timer;
    if (!ui_wifi_is_open()) {
        return;
    }

    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);

    lv_label_set_text(s_state_label, wifi_manager_state_name(st.state));

    if (st.connected) {
        lv_label_set_text_fmt(s_link_label, "%s  |  %s  |  %d dBm", st.ssid, st.ip, st.rssi);
    } else if (st.ssid[0] != '\0') {
        lv_label_set_text_fmt(s_link_label, "%s  |  %s", st.ssid, st.last_error);
    } else {
        lv_label_set_text(s_link_label, st.has_saved_config ? "Saved network, not connected"
                                                            : "No network configured");
    }

    if (s_rebuild_pending) {
        if (st.state == WIFI_MGR_STATE_SCANNING) {
            s_scan_seen = true;
        } else if (s_scan_seen) {
            /* 已观测到扫描开始并结束，说明结果是本轮的新数据 */
            s_rebuild_pending = false;
            s_scan_seen = false;
            rebuild_list();
        }
    }
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

void ui_wifi_init(lv_obj_t *parent)
{
    if (s_overlay != NULL) {
        return;
    }

    s_overlay = lv_obj_create(parent);
    lv_obj_set_scrollable(s_overlay, false);
    lv_obj_set_size(s_overlay, 480, 480);
    lv_obj_set_pos(s_overlay, 0, 0);
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(0x0B162C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_overlay, true);

    /* 顶部栏 */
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
    lv_label_set_text(title, LV_SYMBOL_WIFI " WI-FI");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 28, 0);

    /* 状态卡片 */
    lv_obj_t *status_card = lv_obj_create(s_overlay);
    lv_obj_set_scrollable(status_card, false);
    lv_obj_set_size(status_card, UI_WIFI_CARD_W, 92);
    lv_obj_set_pos(status_card, 22, 68);
    lv_obj_set_style_bg_color(status_card, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(status_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(status_card, 12, LV_PART_MAIN);
    lv_obj_set_style_border_width(status_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(status_card, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_pad_all(status_card, 14, LV_PART_MAIN);

    s_state_label = lv_label_create(status_card);
    lv_label_set_text(s_state_label, "Idle");
    lv_obj_set_style_text_font(s_state_label, &lv_font_montserrat_18, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_state_label, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_align(s_state_label, LV_ALIGN_TOP_LEFT, 0, 0);

    s_link_label = lv_label_create(status_card);
    lv_label_set_text(s_link_label, "--");
    lv_obj_set_style_text_font(s_link_label, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_link_label, lv_color_hex(0xCBD5E1), LV_PART_MAIN);
    lv_obj_set_width(s_link_label, UI_WIFI_CARD_W - 28);
    lv_label_set_long_mode(s_link_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(s_link_label, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* 操作按钮 */
    s_scan_btn = create_action_button(s_overlay, LV_SYMBOL_REFRESH " Scan", 0x1E3A5F,
                                      on_scan_clicked, 140, 44);
    lv_obj_set_pos(s_scan_btn, 22, 172);

    lv_obj_t *disc_btn = create_action_button(s_overlay, "Disconnect", 0x1E3A5F,
                                              on_disconnect_clicked, 140, 44);
    lv_obj_set_pos(disc_btn, 170, 172);

    lv_obj_t *forget_btn = create_action_button(s_overlay, LV_SYMBOL_TRASH " Forget", 0xD92B2B,
                                                on_forget_clicked, 140, 44);
    lv_obj_set_pos(forget_btn, 318, 172);

    /* 接入点列表 */
    s_list = lv_obj_create(s_overlay);
    lv_obj_set_size(s_list, 480, 244);
    lv_obj_set_pos(s_list, 0, 228);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_left(s_list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_list, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_list, 16, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_list, 10, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);

    /* 密码输入对话框 */
    s_pass_overlay = lv_obj_create(parent);
    lv_obj_set_scrollable(s_pass_overlay, false);
    lv_obj_set_size(s_pass_overlay, 480, 480);
    lv_obj_set_pos(s_pass_overlay, 0, 0);
    lv_obj_set_style_bg_color(s_pass_overlay, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pass_overlay, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_pass_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_pass_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_pass_overlay, true);

    lv_obj_t *pass_card = lv_obj_create(s_pass_overlay);
    lv_obj_set_scrollable(pass_card, false);
    lv_obj_set_size(pass_card, UI_WIFI_CARD_W, 150);
    lv_obj_set_pos(pass_card, 22, 26);
    lv_obj_set_style_bg_color(pass_card, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(pass_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(pass_card, 12, LV_PART_MAIN);
    lv_obj_set_style_border_width(pass_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(pass_card, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_pad_all(pass_card, 14, LV_PART_MAIN);

    s_pass_title = lv_label_create(pass_card);
    lv_label_set_text(s_pass_title, "Network");
    lv_obj_set_style_text_font(s_pass_title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_pass_title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(s_pass_title, LV_ALIGN_TOP_LEFT, 0, 0);

    s_pass_ta = lv_textarea_create(pass_card);
    lv_obj_set_size(s_pass_ta, UI_WIFI_CARD_W - 28, 48);
    lv_obj_align(s_pass_ta, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_textarea_set_one_line(s_pass_ta, true);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_textarea_set_max_length(s_pass_ta, WIFI_MGR_PASS_MAX - 1);
    lv_textarea_set_placeholder_text(s_pass_ta, "Password");

    lv_obj_t *cancel_btn = create_action_button(pass_card, "Cancel", 0x1E3A5F,
                                                on_password_cancel, 120, 36);
    lv_obj_align(cancel_btn, LV_ALIGN_TOP_RIGHT, 0, -4);
    lv_obj_set_style_bg_color(cancel_btn, lv_color_hex(0x1E3A5F), LV_PART_MAIN);

    lv_obj_t *kb = lv_keyboard_create(s_pass_overlay);
    lv_obj_set_size(kb, 480, 240);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, s_pass_ta);
    lv_obj_add_event_cb(kb, on_password_ready, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_password_cancel, LV_EVENT_CANCEL, NULL);

    s_timer = lv_timer_create(refresh_cb, UI_WIFI_REFRESH_MS, NULL);
    ESP_LOGI(TAG, "Wi-Fi 面板已创建");
}

void ui_wifi_open(void)
{
    if (s_overlay == NULL) {
        return;
    }

    s_rebuild_pending = true;
    s_scan_seen = false;
    (void)wifi_manager_scan_start();
    rebuild_list();
    lv_obj_set_hidden(s_overlay, false);
    lv_obj_move_foreground(s_overlay);
}

void ui_wifi_close(void)
{
    if (s_pass_overlay != NULL) {
        lv_obj_set_hidden(s_pass_overlay, true);
    }
    if (s_overlay != NULL) {
        lv_obj_set_hidden(s_overlay, true);
    }
}

bool ui_wifi_is_open(void)
{
    if (s_overlay == NULL) {
        return false;
    }
    return !lv_obj_is_hidden(s_overlay);
}
