/*
 * Wi-Fi 配置面板（2.16 英寸 AMOLED 大触控中文版）
 *
 * - 全简体中文界面，≥30px 正文 / ≥32px 按键文字 / ≥72px 列表行与操作键。
 * - 顶部含 76×44 大开关实时启停 Wi-Fi，单列可滚动面板整合状态、扫描/断开/忘记与附近网络列表。
 * - 密码输入采用 4 页 4×4 大按键矩阵（每键 104×58 px，+4px ext click），告别微型手机键盘。
 */

#include "ui_wifi.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "ui_theme.h"
#include "wifi_manager.h"

static const char *TAG = "ui_wifi";

#define UI_WIFI_CARD_W      432
#define UI_WIFI_REFRESH_MS  500U

typedef enum {
    KB_PAGE_NUM = 0,
    KB_PAGE_AM  = 1,
    KB_PAGE_NZ  = 2,
    KB_PAGE_SYM = 3,
} kb_page_t;

static lv_obj_t *s_overlay;
static lv_obj_t *s_wifi_switch;
static lv_obj_t *s_state_label;
static lv_obj_t *s_signal_label;
static lv_obj_t *s_link_label;
static lv_obj_t *s_ap_list;
static lv_obj_t *s_scan_btn;
static lv_obj_t *s_disc_btn;
static lv_obj_t *s_forget_btn;

static lv_obj_t *s_pass_overlay;
static lv_obj_t *s_pass_title;
static lv_obj_t *s_pass_ta;
static lv_obj_t *s_mask_btn_lbl;
static lv_obj_t *s_tab_btns[4];
static lv_obj_t *s_key_btns[16];
static lv_obj_t *s_key_lbls[16];

static lv_timer_t *s_timer;

static char s_selected_ssid[WIFI_MGR_SSID_MAX];
static wifi_mgr_ap_t s_scan_cache[WIFI_MGR_AP_MAX];
static int s_scan_count;
static bool s_rebuild_pending;
static bool s_scan_seen;
static bool s_syncing_switch;
static bool s_last_enabled_known;
static bool s_last_enabled;

static kb_page_t s_kb_page = KB_PAGE_NUM;
static bool s_kb_upper = false;
static bool s_pass_visible = false;

static const char *const k_page_num[16] = {
    "1", "2", "3", "4",
    "5", "6", "7", "8",
    "9", "0", "-", "_",
    ".", "@", "空格", "退格",
};

static const char *const k_page_am_lo[16] = {
    "a", "b", "c", "d",
    "e", "f", "g", "h",
    "i", "j", "k", "l",
    "m", "大小", "空格", "退格",
};

static const char *const k_page_am_hi[16] = {
    "A", "B", "C", "D",
    "E", "F", "G", "H",
    "I", "J", "K", "L",
    "M", "大小", "空格", "退格",
};

static const char *const k_page_nz_lo[16] = {
    "n", "o", "p", "q",
    "r", "s", "t", "u",
    "v", "w", "x", "y",
    "z", "大小", "空格", "退格",
};

static const char *const k_page_nz_hi[16] = {
    "N", "O", "P", "Q",
    "R", "S", "T", "U",
    "V", "W", "X", "Y",
    "Z", "大小", "空格", "退格",
};

static const char *const k_page_sym[16] = {
    "!", "@", "#", "$",
    "%", "^", "&", "*",
    "(", ")", "+", "=",
    "/", "?", ":", "退格",
};

static const char *const *current_kb_labels(void)
{
    switch (s_kb_page) {
    case KB_PAGE_AM:  return s_kb_upper ? k_page_am_hi : k_page_am_lo;
    case KB_PAGE_NZ:  return s_kb_upper ? k_page_nz_hi : k_page_nz_lo;
    case KB_PAGE_SYM: return k_page_sym;
    case KB_PAGE_NUM:
    default:          return k_page_num;
    }
}

static void refresh_keyboard_visuals(void)
{
    const char *const *labels = current_kb_labels();
    for (int i = 0; i < 4; i++) {
        bool active = ((int)s_kb_page == i);
        lv_obj_set_style_bg_color(s_tab_btns[i],
                                  lv_color_hex(active ? 0x1A3D4A : 0x16222E), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_tab_btns[i],
                                      lv_color_hex(active ? UI_THEME_COLOR_ACCENT_CYAN : UI_THEME_COLOR_BORDER),
                                      LV_PART_MAIN);
        lv_obj_set_style_border_width(s_tab_btns[i], active ? 2 : 1, LV_PART_MAIN);
    }
    if (s_tab_btns[1] != NULL) {
        lv_label_set_text(lv_obj_get_child(s_tab_btns[1], 0), s_kb_upper ? "A-M" : "a-m");
    }
    if (s_tab_btns[2] != NULL) {
        lv_label_set_text(lv_obj_get_child(s_tab_btns[2], 0), s_kb_upper ? "N-Z" : "n-z");
    }

    for (int i = 0; i < 16; i++) {
        const char *txt = labels[i];
        lv_label_set_text(s_key_lbls[i], txt);

        bool is_bsp = (strcmp(txt, "退格") == 0);
        bool is_shift = (strcmp(txt, "大小") == 0);
        bool is_space = (strcmp(txt, "空格") == 0);

        uint32_t bg = 0x1A2836;
        uint32_t bd = 0x2F4459;
        if (is_bsp) {
            bg = 0x3D1D24;
            bd = 0x8F3A44;
        } else if (is_shift && s_kb_upper) {
            bg = 0x1B414D;
            bd = UI_THEME_COLOR_ACCENT_CYAN;
        } else if (is_shift || is_space) {
            bg = 0x16222E;
        }

        lv_obj_set_style_bg_color(s_key_btns[i], lv_color_hex(bg), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_key_btns[i], lv_color_hex(bd), LV_PART_MAIN);
        lv_obj_set_style_text_font(s_key_lbls[i],
                                   (strlen(txt) > 1U) ? ui_theme_font_sub() : ui_theme_font_label(),
                                   LV_PART_MAIN);
    }
}

static lv_obj_t *create_action_button(lv_obj_t *parent,
                                      const char *text,
                                      uint32_t bg_hex,
                                      uint32_t border_hex,
                                      lv_event_cb_t cb,
                                      lv_coord_t w,
                                      lv_coord_t h,
                                      const lv_font_t *font)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(border_hex), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    }

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

static const char *signal_strength_zh(int8_t rssi)
{
    if (rssi >= -60) return "强";
    if (rssi >= -76) return "中";
    return "弱";
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

static void on_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_wifi_close();
    }
}

static void on_wifi_switch_changed(lv_event_t *e)
{
    if (s_syncing_switch || lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) {
        return;
    }
    bool en = lv_obj_has_state(s_wifi_switch, LV_STATE_CHECKED);
    if (wifi_manager_set_enabled(en) == ESP_OK) {
        if (en) {
            s_rebuild_pending = true;
            s_scan_seen = false;
            (void)wifi_manager_scan_start();
        } else {
            s_scan_count = 0;
            lv_obj_clean(s_ap_list);
            lv_obj_t *off_lbl = lv_label_create(s_ap_list);
            lv_label_set_text(off_lbl, "无线网络已关闭");
            lv_obj_set_style_text_font(off_lbl, ui_theme_font_body(), LV_PART_MAIN);
            lv_obj_set_style_text_color(off_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        }
    }
}

static void on_scan_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);
    if (!st.enabled) {
        (void)wifi_manager_set_enabled(true);
    }
    if (wifi_manager_scan_start() == ESP_OK) {
        s_rebuild_pending = true;
        s_scan_seen = false;
        ESP_LOGI(TAG, "用户发起 Wi-Fi 扫描");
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
    if (s_pass_ta != NULL) {
        lv_textarea_set_text(s_pass_ta, "");
    }
    s_pass_visible = false;
    if (s_pass_ta != NULL) {
        lv_textarea_set_password_mode(s_pass_ta, true);
    }
    if (s_mask_btn_lbl != NULL) {
        lv_label_set_text(s_mask_btn_lbl, "显");
    }
}

static void on_password_cancel(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        hide_password_dialog();
    }
}

static void on_password_submit(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    const char *pass = lv_textarea_get_text(s_pass_ta);
    esp_err_t err = wifi_manager_connect(s_selected_ssid, (pass != NULL) ? pass : "");
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "提交 Wi-Fi 连接：%s", s_selected_ssid);
    } else {
        ESP_LOGW(TAG, "提交 Wi-Fi 连接失败: %s", esp_err_to_name(err));
    }
    hide_password_dialog();
}

static void on_mask_toggle_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    s_pass_visible = !s_pass_visible;
    lv_textarea_set_password_mode(s_pass_ta, !s_pass_visible);
    lv_label_set_text(s_mask_btn_lbl, s_pass_visible ? "隐" : "显");
}

static void on_kb_tab_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx <= 3) {
        s_kb_page = (kb_page_t)idx;
        refresh_keyboard_visuals();
    }
}

static void on_kb_key_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= 16) {
        return;
    }
    const char *txt = current_kb_labels()[idx];
    if (strcmp(txt, "退格") == 0) {
        lv_textarea_delete_char(s_pass_ta);
    } else if (strcmp(txt, "空格") == 0) {
        lv_textarea_add_char(s_pass_ta, ' ');
    } else if (strcmp(txt, "大小") == 0) {
        s_kb_upper = !s_kb_upper;
        refresh_keyboard_visuals();
    } else {
        lv_textarea_add_text(s_pass_ta, txt);
    }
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
        (void)wifi_manager_connect(s_selected_ssid, "");
        return;
    }

    lv_label_set_text(s_pass_title, s_selected_ssid);
    lv_textarea_set_text(s_pass_ta, "");
    s_pass_visible = false;
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_label_set_text(s_mask_btn_lbl, "显");
    s_kb_page = KB_PAGE_NUM;
    s_kb_upper = false;
    refresh_keyboard_visuals();
    lv_obj_set_hidden(s_pass_overlay, false);
    lv_obj_move_foreground(s_pass_overlay);
}

/* ------------------------------------------------------------------ */
/* 列表与状态刷新                                                      */
/* ------------------------------------------------------------------ */

static void rebuild_list(void)
{
    if (s_ap_list == NULL) {
        return;
    }

    lv_obj_clean(s_ap_list);

    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);
    if (!st.enabled) {
        lv_obj_t *off_lbl = lv_label_create(s_ap_list);
        lv_label_set_text(off_lbl, "无线网络已关闭");
        lv_obj_set_style_text_font(off_lbl, ui_theme_font_body(), LV_PART_MAIN);
        lv_obj_set_style_text_color(off_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        return;
    }

    s_scan_count = wifi_manager_scan_results(s_scan_cache, WIFI_MGR_AP_MAX);
    if (s_scan_count == 0) {
        lv_obj_t *empty = lv_label_create(s_ap_list);
        lv_label_set_text(empty, s_rebuild_pending ? "正在扫描附近网络..." : "暂未发现网络，请点扫描");
        lv_obj_set_style_text_font(empty, ui_theme_font_body(), LV_PART_MAIN);
        lv_obj_set_style_text_color(empty, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
        return;
    }

    for (int i = 0; i < s_scan_count; i++) {
        bool is_current = st.connected && (strcmp(st.ssid, s_scan_cache[i].ssid) == 0);
        lv_obj_t *row = lv_button_create(s_ap_list);
        lv_obj_set_size(row, UI_WIFI_CARD_W, 72);
        lv_obj_set_style_bg_color(row, lv_color_hex(is_current ? 0x16333D : UI_THEME_COLOR_SURFACE),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(row, 18, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, is_current ? 2 : 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(row, lv_color_hex(is_current ? UI_THEME_COLOR_ACCENT_CYAN
                                                                   : UI_THEME_COLOR_BORDER),
                                      LV_PART_MAIN);
        lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_hor(row, 18, LV_PART_MAIN);
        lv_obj_add_event_cb(row, on_ap_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text(name, s_scan_cache[i].ssid);
        lv_obj_set_style_text_font(name, ui_theme_font_body(), LV_PART_MAIN);
        lv_obj_set_style_text_color(name, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_set_width(name, 278);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *meta = lv_label_create(row);
        lv_label_set_text_fmt(meta, "%s·%s",
                              s_scan_cache[i].secure ? "加密" : "开放",
                              signal_strength_zh(s_scan_cache[i].rssi));
        lv_obj_set_style_text_font(meta, ui_theme_font_sub(), LV_PART_MAIN);
        lv_obj_set_style_text_color(meta,
                                    lv_color_hex(is_current ? UI_THEME_COLOR_MARKET_GREEN
                                                            : UI_THEME_COLOR_TEXT_MUTED),
                                    LV_PART_MAIN);
        lv_obj_align(meta, LV_ALIGN_RIGHT_MID, 0, 0);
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

    if (!s_last_enabled_known || s_last_enabled != st.enabled) {
        s_last_enabled_known = true;
        s_last_enabled = st.enabled;
        s_syncing_switch = true;
        if (st.enabled) {
            lv_obj_add_state(s_wifi_switch, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(s_wifi_switch, LV_STATE_CHECKED);
        }
        s_syncing_switch = false;
        if (!st.enabled) {
            rebuild_list();
        }
    }

    lv_label_set_text(s_state_label, wifi_manager_state_name(st.state));
    uint32_t st_hex = UI_THEME_COLOR_TEXT_MUTED;
    if (st.connected) {
        st_hex = UI_THEME_COLOR_MARKET_GREEN;
    } else if (st.state == WIFI_MGR_STATE_CONNECTING || st.state == WIFI_MGR_STATE_SCANNING) {
        st_hex = UI_THEME_COLOR_ACCENT_CYAN;
    } else if (st.state == WIFI_MGR_STATE_RECONNECTING) {
        st_hex = UI_THEME_COLOR_AMBER;
    }
    lv_obj_set_style_text_color(s_state_label, lv_color_hex(st_hex), LV_PART_MAIN);

    if (!st.enabled) {
        lv_label_set_text(s_signal_label, "已关闭");
        lv_label_set_text(s_link_label, "打开右上角开关后扫描附近网络");
    } else if (st.connected) {
        lv_label_set_text_fmt(s_signal_label, "信号 %s", signal_strength_zh(st.rssi));
        lv_label_set_text_fmt(s_link_label, "%s  %s", st.ssid, st.ip);
    } else if (st.ssid[0] != '\0') {
        lv_label_set_text(s_signal_label, "");
        lv_label_set_text_fmt(s_link_label, "%s", st.ssid);
    } else {
        lv_label_set_text(s_signal_label, "");
        lv_label_set_text(s_link_label, st.has_saved_config ? "已保存网络，尚未连接" : "无已保存网络");
    }

    if (s_rebuild_pending) {
        if (st.state == WIFI_MGR_STATE_SCANNING) {
            s_scan_seen = true;
        } else if (s_scan_seen || !st.enabled) {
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
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_overlay, true);

    /* 顶部栏：圆角安全边距 96×58 返回键 + 居中 36px 标题 + 76×44 大开关 */
    lv_obj_t *header = lv_obj_create(s_overlay);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_size(header, 480, 84);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(header, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(header, 0, LV_PART_MAIN);

    lv_obj_t *back_btn = create_action_button(header, "返回", 0x192736, 0x2B4056,
                                              on_back_clicked, 96, 58, ui_theme_font_body());
    lv_obj_set_ext_click_area(back_btn, 8);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 24, 4);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "无线网络");
    lv_obj_set_style_text_font(title, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 4);

    s_wifi_switch = lv_switch_create(header);
    lv_obj_set_size(s_wifi_switch, 76, 44);
    lv_obj_set_ext_click_area(s_wifi_switch, 12);
    lv_obj_align(s_wifi_switch, LV_ALIGN_RIGHT_MID, -24, 4);
    lv_obj_set_style_bg_color(s_wifi_switch, lv_color_hex(0x283848), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_wifi_switch, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN),
                              LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_wifi_switch, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_add_event_cb(s_wifi_switch, on_wifi_switch_changed, LV_EVENT_VALUE_CHANGED, NULL);

    /* 单一连续垂直滚动主体 */
    lv_obj_t *body = lv_obj_create(s_overlay);
    lv_obj_set_size(body, 480, 396);
    lv_obj_set_pos(body, 0, 84);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(body, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(body, 24, LV_PART_MAIN);
    lv_obj_set_style_pad_top(body, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(body, 24, LV_PART_MAIN);
    lv_obj_set_style_pad_row(body, 10, LV_PART_MAIN);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);

    /* 状态卡 */
    lv_obj_t *status_card = lv_obj_create(body);
    lv_obj_set_scrollable(status_card, false);
    lv_obj_set_size(status_card, UI_WIFI_CARD_W, 94);
    lv_obj_set_style_bg_color(status_card, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(status_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(status_card, 20, LV_PART_MAIN);
    lv_obj_set_style_border_width(status_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(status_card, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(status_card, 18, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(status_card, 14, LV_PART_MAIN);

    s_state_label = lv_label_create(status_card);
    lv_label_set_text(s_state_label, "未连接");
    lv_obj_set_style_text_font(s_state_label, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_state_label, lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
    lv_obj_align(s_state_label, LV_ALIGN_TOP_LEFT, 0, 0);

    s_signal_label = lv_label_create(status_card);
    lv_label_set_text(s_signal_label, "");
    lv_obj_set_style_text_font(s_signal_label, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_signal_label, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_align(s_signal_label, LV_ALIGN_TOP_RIGHT, 0, 4);

    s_link_label = lv_label_create(status_card);
    lv_label_set_text(s_link_label, "等待状态");
    lv_obj_set_style_text_font(s_link_label, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_link_label, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_set_width(s_link_label, UI_WIFI_CARD_W - 36);
    lv_label_set_long_mode(s_link_label, LV_LABEL_LONG_DOT);
    lv_obj_align(s_link_label, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* 大号操作行（72px 高） */
    lv_obj_t *act_row = lv_obj_create(body);
    lv_obj_remove_style_all(act_row);
    lv_obj_set_scrollable(act_row, false);
    lv_obj_set_size(act_row, UI_WIFI_CARD_W, 72);
    lv_obj_set_flex_flow(act_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(act_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_scan_btn = create_action_button(act_row, "扫描", 0x1A3442, UI_THEME_COLOR_ACCENT_CYAN,
                                      on_scan_clicked, 136, 72, ui_theme_font_body());
    s_disc_btn = create_action_button(act_row, "断开", 0x192736, 0x2F455C,
                                      on_disconnect_clicked, 136, 72, ui_theme_font_body());
    s_forget_btn = create_action_button(act_row, "忘记", 0x4A171C, UI_THEME_COLOR_BRAND_RED,
                                        on_forget_clicked, 136, 72, ui_theme_font_body());

    lv_obj_t *sec_lbl = lv_label_create(body);
    lv_label_set_text(sec_lbl, "附近网络");
    lv_obj_set_style_text_font(sec_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(sec_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);

    s_ap_list = lv_obj_create(body);
    lv_obj_remove_style_all(s_ap_list);
    lv_obj_set_scrollable(s_ap_list, false);
    lv_obj_set_size(s_ap_list, UI_WIFI_CARD_W, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_ap_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_ap_list, 10, LV_PART_MAIN);

    /* 大触控 4×4 分页密码输入浮层 */
    s_pass_overlay = lv_obj_create(parent);
    lv_obj_set_scrollable(s_pass_overlay, false);
    lv_obj_set_size(s_pass_overlay, 480, 480);
    lv_obj_set_pos(s_pass_overlay, 0, 0);
    lv_obj_set_style_bg_color(s_pass_overlay, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pass_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_pass_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_pass_overlay, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_pass_overlay, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_pass_overlay, true);

    lv_obj_t *p_cancel = create_action_button(s_pass_overlay, "取消", 0x192736, 0x2F455C,
                                              on_password_cancel, 92, 58, ui_theme_font_body());
    lv_obj_set_ext_click_area(p_cancel, 6);
    lv_obj_set_pos(p_cancel, 26, 16);

    s_pass_title = lv_label_create(s_pass_overlay);
    lv_label_set_text(s_pass_title, "网络");
    lv_obj_set_style_text_font(s_pass_title, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_pass_title, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_width(s_pass_title, 220);
    lv_obj_set_style_text_align(s_pass_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(s_pass_title, LV_LABEL_LONG_DOT);
    lv_obj_align(s_pass_title, LV_ALIGN_TOP_MID, 0, 28);

    lv_obj_t *p_conn = create_action_button(s_pass_overlay, "连接", 0x1E4D3E, 0x4DC496,
                                            on_password_submit, 92, 58, ui_theme_font_body());
    lv_obj_set_ext_click_area(p_conn, 6);
    lv_obj_set_pos(p_conn, 362, 16);

    s_pass_ta = lv_textarea_create(s_pass_overlay);
    lv_obj_set_size(s_pass_ta, 344, 58);
    lv_obj_set_pos(s_pass_ta, 24, 82);
    lv_textarea_set_one_line(s_pass_ta, true);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_textarea_set_max_length(s_pass_ta, WIFI_MGR_PASS_MAX - 1);
    lv_textarea_set_placeholder_text(s_pass_ta, "输入密码");
    lv_obj_set_style_bg_color(s_pass_ta, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_border_width(s_pass_ta, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_pass_ta, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(s_pass_ta, 16, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_pass_ta, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_pass_ta, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);

    lv_obj_t *mask_btn = create_action_button(s_pass_overlay, "显", 0x192736, 0x2F455C,
                                              on_mask_toggle_clicked, 80, 58, ui_theme_font_body());
    lv_obj_set_pos(mask_btn, 376, 82);
    s_mask_btn_lbl = lv_obj_get_child(mask_btn, 0);

    static const char *const k_tab_names[4] = { "123", "a-m", "n-z", "符号" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *tb = lv_button_create(s_pass_overlay);
        lv_obj_set_size(tb, 102, 52);
        lv_obj_set_pos(tb, 24 + i * 110, 148);
        lv_obj_set_style_radius(tb, 14, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(tb, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_shadow_width(tb, 0, LV_PART_MAIN);
        lv_obj_add_event_cb(tb, on_kb_tab_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *tl = lv_label_create(tb);
        lv_label_set_text(tl, k_tab_names[i]);
        lv_obj_set_style_text_font(tl, ui_theme_font_sub(), LV_PART_MAIN);
        lv_obj_set_style_text_color(tl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_center(tl);
        s_tab_btns[i] = tb;
    }

    for (int i = 0; i < 16; i++) {
        lv_obj_t *kb = lv_button_create(s_pass_overlay);
        lv_obj_set_size(kb, 102, 56);
        lv_obj_set_ext_click_area(kb, 4);
        lv_obj_set_pos(kb, 24 + (i % 4) * 110, 208 + (i / 4) * 63);
        lv_obj_set_style_radius(kb, 14, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(kb, 1, LV_PART_MAIN);
        lv_obj_set_style_shadow_width(kb, 0, LV_PART_MAIN);
        lv_obj_add_event_cb(kb, on_kb_key_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *kl = lv_label_create(kb);
        lv_label_set_text(kl, "");
        lv_obj_set_style_text_color(kl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_center(kl);
        s_key_btns[i] = kb;
        s_key_lbls[i] = kl;
    }

    refresh_keyboard_visuals();
    s_timer = lv_timer_create(refresh_cb, UI_WIFI_REFRESH_MS, NULL);
    ESP_LOGI(TAG, "2.16寸大触控中文 Wi-Fi 面板已创建");
}

void ui_wifi_open(void)
{
    if (s_overlay == NULL) {
        return;
    }

    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);
    s_last_enabled_known = false;

    if (st.enabled) {
        s_rebuild_pending = true;
        s_scan_seen = false;
        (void)wifi_manager_scan_start();
    } else {
        s_rebuild_pending = false;
    }
    rebuild_list();
    lv_obj_set_hidden(s_overlay, false);
    lv_obj_move_foreground(s_overlay);
    refresh_cb(NULL);
}

void ui_wifi_close(void)
{
    hide_password_dialog();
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
