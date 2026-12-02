/*
 * 极简三行股票行情全屏页面
 *
 * 严格遵循 MARKET_UI_SPEC.md：
 *  - 严禁绘制 K 线、折线图、成交量、市盈率或开高低收。
 *  - 涨跌色只作用于第三行文本，背景固定哑光深松岩渐变 (#192624 -> #101718)。
 *  - 点击首行名称/代码热区弹出代码键盘与快捷选股浮层，弹出期间锁定滑屏手势。
 */

#include "ui_market.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "market_logic.h"
#include "market_service.h"
#include "ui_fonts.h"
#include "ui_gesture.h"
#include "ui_theme.h"

static const char *TAG = "ui_market";

#define MKT_VIEW_SIZE      480
#define MKT_CARD_SIZE      464
#define MKT_REFRESH_MS     1000U
#define MKT_CODE_INPUT_MAX 8U
#define MKT_HEADER_HOT_Y   150

typedef struct {
    const char *instrument;
    const char *label;
} mkt_preset_t;

static const mkt_preset_t k_presets[3] = {
    { "SSE:000001",  "上证" },
    { "HKEX:00700",  "腾讯" },
    { "NASDAQ:QCOM", "高通" },
};

static lv_obj_t *s_view;
static lv_obj_t *s_card;
static lv_timer_t *s_timer;

/* 三行主界面控件 */
static lv_obj_t *s_name_lbl;
static lv_obj_t *s_sym_lbl;
static lv_obj_t *s_badge_dot;
static lv_obj_t *s_badge_lbl;
static lv_obj_t *s_price_lbl;
static lv_obj_t *s_delta_lbl;

/* 代码键盘 / 候选确认浮层 */
static lv_obj_t *s_keypad_modal;
static lv_obj_t *s_code_lbl;
static lv_obj_t *s_lookup_msg_lbl;
static lv_obj_t *s_cand_box;
static lv_obj_t *s_cand_btns[MARKET_LOOKUP_MAX_CANDIDATES];
static lv_obj_t *s_cand_lbls[MARKET_LOOKUP_MAX_CANDIDATES];

static bool s_modal_open;
static bool s_awaiting_lookup;
static char s_code_buf[MKT_CODE_INPUT_MAX + 1U];
static char s_last_inst[API_INSTRUMENT_MAX];
static char s_last_name[API_NAME_MAX];
static char s_last_price[24];
static char s_last_delta[40];
static uint32_t s_last_delta_color = UINT32_MAX;
static market_badge_t s_last_badge = MARKET_BADGE_ERROR;
static bool s_first_paint = true;

static void make_static_nonclickable(lv_obj_t *obj)
{
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
}

static const char *fallback_name_for(const char *instrument)
{
    if (strcmp(instrument, "SSE:000001") == 0)  return "上证指数";
    if (strcmp(instrument, "HKEX:00700") == 0)  return "腾讯控股";
    if (strcmp(instrument, "NASDAQ:QCOM") == 0) return "高通";
    return market_extract_symbol(instrument);
}

static void sync_code_label(void)
{
    if (s_code_lbl == NULL) {
        return;
    }
    if (s_code_buf[0] == '\0') {
        lv_label_set_text(s_code_lbl, "输入代码");
        lv_obj_set_style_text_color(s_code_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    } else {
        lv_label_set_text(s_code_lbl, s_code_buf);
        lv_obj_set_style_text_color(s_code_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    }
}

static void close_keypad(void)
{
    if (!s_modal_open) {
        return;
    }
    s_modal_open = false;
    s_awaiting_lookup = false;
    s_code_buf[0] = '\0';
    ui_gesture_set_locked(false);
    market_service_clear_lookup_state();
    if (s_keypad_modal != NULL) {
        lv_obj_set_hidden(s_keypad_modal, true);
    }
}

static void open_keypad(void)
{
    if (s_modal_open || s_keypad_modal == NULL) {
        return;
    }
    s_modal_open = true;
    s_awaiting_lookup = false;
    s_code_buf[0] = '\0';
    market_service_clear_lookup_state();
    sync_code_label();
    lv_label_set_text(s_lookup_msg_lbl, "支持 6 位 A 股或快捷切换");
    lv_obj_set_hidden(s_cand_box, true);
    lv_obj_set_hidden(s_keypad_modal, false);
    ui_gesture_set_locked(true);
}

static void sync_lookup_modal(const market_snapshot_t *snap)
{
    if (!s_modal_open) {
        return;
    }

    if (s_awaiting_lookup && snap->lookup_state == MARKET_LOOKUP_IDLE) {
        close_keypad();
        return;
    }

    if (snap->lookup_msg[0] != '\0') {
        lv_label_set_text(s_lookup_msg_lbl, snap->lookup_msg);
    }

    if (snap->lookup_state == MARKET_LOOKUP_AMBIGUOUS && snap->lookup_candidate_count > 0U) {
        lv_obj_set_hidden(s_cand_box, false);
        for (uint8_t i = 0; i < MARKET_LOOKUP_MAX_CANDIDATES; i++) {
            if (i < snap->lookup_candidate_count) {
                char line[64];
                snprintf(line, sizeof(line), "%s  %s",
                         snap->lookup_candidates[i].name,
                         snap->lookup_candidates[i].instrument);
                lv_label_set_text(s_cand_lbls[i], line);
                lv_obj_set_hidden(s_cand_btns[i], false);
            } else {
                lv_obj_set_hidden(s_cand_btns[i], true);
            }
        }
    } else {
        lv_obj_set_hidden(s_cand_box, true);
    }
}

static void refresh_market_view(void)
{
    if (s_view == NULL) {
        return;
    }

    market_snapshot_t snap;
    market_service_get_snapshot(&snap);

    const char *inst = snap.instrument[0] != '\0' ? snap.instrument : MARKET_DEFAULT_INSTRUMENT;
    const char *name = (snap.has_data && snap.data.name[0] != '\0')
                           ? snap.data.name
                           : fallback_name_for(inst);
    const char *sym = market_extract_symbol(inst);

    if (s_first_paint || strcmp(s_last_inst, inst) != 0 || strcmp(s_last_name, name) != 0) {
        snprintf(s_last_inst, sizeof(s_last_inst), "%s", inst);
        snprintf(s_last_name, sizeof(s_last_name), "%s", name);
        lv_label_set_text(s_name_lbl, name);
        lv_label_set_text(s_sym_lbl, sym);
    }

    market_badge_t badge = market_derive_badge(&snap);
    if (s_first_paint || badge != s_last_badge) {
        s_last_badge = badge;
        uint32_t dot_hex = market_badge_color_hex(badge);
        lv_obj_set_style_bg_color(s_badge_dot, lv_color_hex(dot_hex), LV_PART_MAIN);
        lv_label_set_text(s_badge_lbl, market_badge_text(badge));
        lv_obj_set_style_text_color(s_badge_lbl, lv_color_hex(dot_hex), LV_PART_MAIN);
    }

    char price_buf[24] = "--.--";
    char delta_buf[40] = "--.-- (--.--)";
    uint32_t delta_color = MARKET_COLOR_FLAT;

    if (snap.has_data) {
        (void)market_format_price(snap.data.last, price_buf, sizeof(price_buf));
        (void)market_format_delta(snap.data.change, snap.data.change_pct_bp,
                                  delta_buf, sizeof(delta_buf));
        delta_color = market_delta_color_hex(inst, market_quote_direction(&snap.data));
    }

    if (s_first_paint || strcmp(s_last_price, price_buf) != 0) {
        snprintf(s_last_price, sizeof(s_last_price), "%s", price_buf);
        const lv_font_t *pfont = (strlen(price_buf) >= 8U)
                                     ? ui_theme_font_num_56()
                                     : ui_theme_font_num_lg();
        lv_obj_set_style_text_font(s_price_lbl, pfont, LV_PART_MAIN);
        lv_label_set_text(s_price_lbl, price_buf);
    }

    if (s_first_paint || strcmp(s_last_delta, delta_buf) != 0 || delta_color != s_last_delta_color) {
        snprintf(s_last_delta, sizeof(s_last_delta), "%s", delta_buf);
        s_last_delta_color = delta_color;
        lv_label_set_text(s_delta_lbl, delta_buf);
        lv_obj_set_style_text_color(s_delta_lbl, lv_color_hex(delta_color), LV_PART_MAIN);
    }

    s_first_paint = false;
    sync_lookup_modal(&snap);
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    refresh_market_view();
}

/* ------------------------------------------------------------------ */
/* 键盘与快捷按钮事件                                                  */
/* ------------------------------------------------------------------ */

static void preset_btn_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= (int)(sizeof(k_presets) / sizeof(k_presets[0]))) {
        return;
    }
    (void)market_service_set_instrument(k_presets[idx].instrument);
    close_keypad();
    refresh_market_view();
}

static void digit_btn_cb(lv_event_t *e)
{
    const char *ch = (const char *)lv_event_get_user_data(e);
    if (ch == NULL || ch[0] == '\0') {
        return;
    }
    size_t len = strlen(s_code_buf);
    if (len < MKT_CODE_INPUT_MAX) {
        s_code_buf[len] = ch[0];
        s_code_buf[len + 1U] = '\0';
        sync_code_label();
    }
}

static void clear_btn_cb(lv_event_t *e)
{
    (void)e;
    s_code_buf[0] = '\0';
    sync_code_label();
}

static void backspace_btn_cb(lv_event_t *e)
{
    (void)e;
    size_t len = strlen(s_code_buf);
    if (len > 0U) {
        s_code_buf[len - 1U] = '\0';
        sync_code_label();
    }
}

static void cancel_btn_cb(lv_event_t *e)
{
    (void)e;
    close_keypad();
}

static void submit_btn_cb(lv_event_t *e)
{
    (void)e;
    if (s_code_buf[0] == '\0') {
        lv_label_set_text(s_lookup_msg_lbl, "请先输入股票代码");
        return;
    }
    s_awaiting_lookup = true;
    (void)market_service_lookup_code(s_code_buf);
    refresh_market_view();
}

static void cand_btn_cb(lv_event_t *e)
{
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    market_snapshot_t snap;
    market_service_get_snapshot(&snap);
    if (idx < snap.lookup_candidate_count) {
        (void)market_service_set_instrument(snap.lookup_candidates[idx].instrument);
        close_keypad();
        refresh_market_view();
    }
}

static lv_obj_t *make_modal_btn(lv_obj_t *parent,
                                int32_t w,
                                int32_t h,
                                uint32_t bg_hex,
                                uint32_t border_hex,
                                const char *text,
                                const lv_font_t *font,
                                lv_event_cb_t cb,
                                void *user_data)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(border_hex), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 14, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xF5F3EC), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

static void build_keypad_modal(void)
{
    s_keypad_modal = lv_obj_create(s_view);
    lv_obj_set_scrollable(s_keypad_modal, false);
    lv_obj_set_size(s_keypad_modal, 456, 456);
    lv_obj_center(s_keypad_modal);
    lv_obj_set_style_bg_color(s_keypad_modal, lv_color_hex(0x111B1D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_keypad_modal, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_keypad_modal, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_keypad_modal, lv_color_hex(0x2E3F3C), LV_PART_MAIN);
    lv_obj_set_style_radius(s_keypad_modal, 36, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_keypad_modal, 16, LV_PART_MAIN);
    lv_obj_set_hidden(s_keypad_modal, true);

    /* 输入显示区 */
    s_code_lbl = lv_label_create(s_keypad_modal);
    lv_label_set_text(s_code_lbl, "输入代码");
    lv_obj_set_style_text_font(s_code_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_code_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_align(s_code_lbl, LV_ALIGN_TOP_LEFT, 4, 0);

    s_lookup_msg_lbl = lv_label_create(s_keypad_modal);
    lv_label_set_text(s_lookup_msg_lbl, "支持 6 位 A 股或快捷切换");
    lv_obj_set_style_text_font(s_lookup_msg_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_lookup_msg_lbl, lv_color_hex(0x8C9896), LV_PART_MAIN);
    lv_obj_align(s_lookup_msg_lbl, LV_ALIGN_TOP_LEFT, 4, 42);
    lv_obj_set_width(s_lookup_msg_lbl, 412);
    lv_label_set_long_mode(s_lookup_msg_lbl, LV_LABEL_LONG_DOT);

    /* 快捷切换行：上证 / 腾讯 / 高通 */
    lv_obj_t *preset_row = lv_obj_create(s_keypad_modal);
    lv_obj_remove_style_all(preset_row);
    lv_obj_set_scrollable(preset_row, false);
    lv_obj_set_size(preset_row, 424, 48);
    lv_obj_align(preset_row, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_flex_flow(preset_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(preset_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    for (int i = 0; i < 3; i++) {
        make_modal_btn(preset_row, 134, 48, 0x1A2827, 0x314542,
                       k_presets[i].label, ui_theme_font_sub(),
                       preset_btn_cb, (void *)(intptr_t)i);
    }

    /* 4×3 大触控数字键盘 */
    static const char *const k_digits[9] = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };
    lv_obj_t *grid = lv_obj_create(s_keypad_modal);
    lv_obj_remove_style_all(grid);
    lv_obj_set_scrollable(grid, false);
    lv_obj_set_size(grid, 424, 234);
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 128);

    const int32_t bw = 136;
    const int32_t bh = 54;
    const int32_t gx = 144;
    const int32_t gy = 59;

    for (int i = 0; i < 9; i++) {
        lv_obj_t *b = make_modal_btn(grid, bw, bh, 0x1D2829, 0x2F3E3E,
                                     k_digits[i], ui_theme_font_label(),
                                     digit_btn_cb, (void *)k_digits[i]);
        lv_obj_set_pos(b, (i % 3) * gx, (i / 3) * gy);
    }

    lv_obj_t *clr = make_modal_btn(grid, bw, bh, 0x192324, 0x2F3E3E,
                                   "清空", ui_theme_font_body(), clear_btn_cb, NULL);
    lv_obj_set_pos(clr, 0, 3 * gy);

    static const char k_zero[] = "0";
    lv_obj_t *zero = make_modal_btn(grid, bw, bh, 0x1D2829, 0x2F3E3E,
                                    k_zero, ui_theme_font_label(), digit_btn_cb, (void *)k_zero);
    lv_obj_set_pos(zero, gx, 3 * gy);

    lv_obj_t *bsp = make_modal_btn(grid, bw, bh, 0x192324, 0x2F3E3E,
                                   "退格", ui_theme_font_body(), backspace_btn_cb, NULL);
    lv_obj_set_pos(bsp, 2 * gx, 3 * gy);

    /* 底部动作行：取消 / 查询（56px 高） */
    lv_obj_t *act_row = lv_obj_create(s_keypad_modal);
    lv_obj_remove_style_all(act_row);
    lv_obj_set_scrollable(act_row, false);
    lv_obj_set_size(act_row, 424, 58);
    lv_obj_align(act_row, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(act_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(act_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    make_modal_btn(act_row, 206, 56, 0x1E2628, 0x354244,
                   "取消", ui_theme_font_label(), cancel_btn_cb, NULL);
    make_modal_btn(act_row, 206, 56, 0x234A42, 0x4DC496,
                   "查询", ui_theme_font_label(), submit_btn_cb, NULL);

    /* 歧义候选确认面板（默认隐藏） */
    s_cand_box = lv_obj_create(s_keypad_modal);
    lv_obj_set_scrollable(s_cand_box, false);
    lv_obj_set_size(s_cand_box, 424, 286);
    lv_obj_align(s_cand_box, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_style_bg_color(s_cand_box, lv_color_hex(0x111B1D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_cand_box, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_cand_box, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_cand_box, 4, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_cand_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_cand_box, 10, LV_PART_MAIN);
    lv_obj_set_hidden(s_cand_box, true);

    for (uint8_t i = 0; i < MARKET_LOOKUP_MAX_CANDIDATES; i++) {
        lv_obj_t *cb = make_modal_btn(s_cand_box, 412, 64, 0x1A2827, 0x3A534E,
                                      "", ui_theme_font_body(),
                                      cand_btn_cb, (void *)(uintptr_t)i);
        s_cand_btns[i] = cb;
        s_cand_lbls[i] = lv_obj_get_child(cb, 0);
        lv_obj_set_hidden(cb, true);
    }
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

void ui_market_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    s_view = lv_obj_create(parent);
    make_static_nonclickable(s_view);
    lv_obj_set_size(s_view, MKT_VIEW_SIZE, MKT_VIEW_SIZE);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);

    /* 哑光深松岩渐变圆角主卡 */
    s_card = lv_obj_create(s_view);
    make_static_nonclickable(s_card);
    lv_obj_set_size(s_card, MKT_CARD_SIZE, MKT_CARD_SIZE);
    lv_obj_center(s_card);
    lv_obj_set_style_bg_color(s_card, lv_color_hex(0x192624), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(s_card, lv_color_hex(0x101718), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(s_card, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_card, lv_color_hex(0x2B3B38), LV_PART_MAIN);
    lv_obj_set_style_radius(s_card, 44, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_card, 30, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_card, 30, LV_PART_MAIN);

    /* 第一行：左（36px 名称 + 24px 代码）+ 右（状态点 + 24px 状态词） */
    lv_obj_t *row1_left = lv_obj_create(s_card);
    lv_obj_remove_style_all(row1_left);
    make_static_nonclickable(row1_left);
    lv_obj_set_size(row1_left, 300, LV_SIZE_CONTENT);
    lv_obj_align(row1_left, LV_ALIGN_TOP_LEFT, 0, 2);
    lv_obj_set_flex_flow(row1_left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1_left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row1_left, 10, LV_PART_MAIN);

    s_name_lbl = lv_label_create(row1_left);
    lv_label_set_text(s_name_lbl, "上证指数");
    lv_obj_set_style_text_font(s_name_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_name_lbl, lv_color_hex(0xF5F3EC), LV_PART_MAIN);
    make_static_nonclickable(s_name_lbl);

    s_sym_lbl = lv_label_create(row1_left);
    lv_label_set_text(s_sym_lbl, "000001");
    lv_obj_set_style_text_font(s_sym_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_sym_lbl, lv_color_hex(0x8C9896), LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_sym_lbl, 2, LV_PART_MAIN);
    make_static_nonclickable(s_sym_lbl);

    lv_obj_t *row1_right = lv_obj_create(s_card);
    lv_obj_remove_style_all(row1_right);
    make_static_nonclickable(row1_right);
    lv_obj_set_size(row1_right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(row1_right, LV_ALIGN_TOP_RIGHT, 0, 8);
    lv_obj_set_flex_flow(row1_right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1_right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row1_right, 8, LV_PART_MAIN);

    s_badge_dot = lv_obj_create(row1_right);
    lv_obj_remove_style_all(s_badge_dot);
    make_static_nonclickable(s_badge_dot);
    lv_obj_set_size(s_badge_dot, 10, 10);
    lv_obj_set_style_radius(s_badge_dot, 5, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_badge_dot, LV_OPA_COVER, LV_PART_MAIN);

    s_badge_lbl = lv_label_create(row1_right);
    lv_label_set_text(s_badge_lbl, "同步中");
    lv_obj_set_style_text_font(s_badge_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    make_static_nonclickable(s_badge_lbl);

    /* 第二行：中央主视觉 96px SemiBold 等宽价格 */
    s_price_lbl = lv_label_create(s_card);
    lv_label_set_text(s_price_lbl, "--.--");
    lv_obj_set_style_text_font(s_price_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_price_lbl, lv_color_hex(0xF5F3EC), LV_PART_MAIN);
    lv_obj_set_width(s_price_lbl, 404);
    lv_obj_set_style_text_align(s_price_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_price_lbl, LV_ALIGN_CENTER, 0, -14);
    make_static_nonclickable(s_price_lbl);

    /* 第三行：紧邻价格下方的居中 36px 涨跌额与涨跌幅 */
    s_delta_lbl = lv_label_create(s_card);
    lv_label_set_text(s_delta_lbl, "--.-- (--.--)");
    lv_obj_set_style_text_font(s_delta_lbl, ui_theme_font_num_md(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_delta_lbl, lv_color_hex(MARKET_COLOR_FLAT), LV_PART_MAIN);
    lv_obj_set_width(s_delta_lbl, 404);
    lv_obj_set_style_text_align(s_delta_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_delta_lbl, LV_ALIGN_CENTER, 0, 68);
    make_static_nonclickable(s_delta_lbl);

    build_keypad_modal();
    refresh_market_view();

    s_timer = lv_timer_create(timer_cb, MKT_REFRESH_MS, NULL);
    lv_timer_pause(s_timer);

    ESP_LOGI(TAG, "极简三行股票行情页面已创建（点击首行唤起代码输入键盘）");
}

void ui_market_set_active(bool active)
{
    if (s_view == NULL || s_timer == NULL) {
        return;
    }

    market_service_set_active_polling(active);

    if (active) {
        refresh_market_view();
        lv_timer_resume(s_timer);
    } else {
        lv_timer_pause(s_timer);
        close_keypad();
    }
}

void ui_market_on_tap(int32_t x, int32_t y)
{
    (void)x;
    if (s_view == NULL || s_modal_open) {
        return;
    }

    if (y <= MKT_HEADER_HOT_Y) {
        open_keypad();
    } else {
        (void)market_service_request_refresh();
        refresh_market_view();
    }
}
