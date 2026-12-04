/*
 * 极简三层 A 股行情全屏页面（DataBull 上证指数 MVP）
 *
 * - 保留产品 480×480 哑光深松岩渐变圆角主卡与三层视觉规范。
 * - 严禁绘制 K 线、曲线图、Sparkline、成交量、最高/最低、开盘价、多标的键盘或新闻。
 * - A 股配色严格由 change_amount 正负决定：红涨 (0xE86B6F) / 绿跌 (0x4DC496) / 平盘中性灰。
 * - 界面刷新定时器仅读取后台线程安全快照更新文本，绝不发起任何网络请求。
 */

#include "ui_market.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "market_logic.h"
#include "market_service.h"
#include "ui_theme.h"

static const char *TAG = "ui_market";

#define MKT_VIEW_SIZE      480
#define MKT_CARD_SIZE      464
#define MKT_UI_POLL_MS     500U

static lv_obj_t *s_view;
static lv_obj_t *s_card;
static lv_timer_t *s_timer;

static lv_obj_t *s_name_lbl;
static lv_obj_t *s_sym_lbl;
static lv_obj_t *s_badge_dot;
static lv_obj_t *s_badge_lbl;
static lv_obj_t *s_price_lbl;
static lv_obj_t *s_delta_lbl;
static lv_obj_t *s_meta_lbl;

static char s_last_name[40];
static char s_last_sym[16];
static char s_last_price[24];
static char s_last_delta[40];
static char s_last_meta[48];
static uint32_t s_last_delta_color = UINT32_MAX;
static market_status_t s_last_state = (market_status_t)-1;
static bool s_first_paint = true;

static void make_static_nonclickable(lv_obj_t *obj)
{
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
}

static void format_meta_hint(const market_snapshot_t *snap, char *out, size_t out_cap)
{
    if (snap == NULL || out == NULL || out_cap == 0U) {
        return;
    }

    if (snap->state == MARKET_STATE_NOT_CONFIGURED && !snap->has_data) {
        snprintf(out, out_cap, "请先配置 DataBull Token");
        return;
    }

    if (snap->has_data) {
        char hhmm[8];
        if (market_format_fetch_hhmm_cst(snap->quote.fetch_timestamp, hhmm, sizeof(hhmm))) {
            if (snap->state == MARKET_STATE_AUTH_ERROR) {
                snprintf(out, out_cap, "缓存 %s · Token 认证失败", hhmm);
            } else if (snap->state == MARKET_STATE_PERMISSION_ERROR) {
                snprintf(out, out_cap, "缓存 %s · 接口无权限", hhmm);
            } else if (snap->state == MARKET_STATE_RATE_LIMITED) {
                snprintf(out, out_cap, "缓存 %s · 请求限流中", hhmm);
            } else if (snap->state == MARKET_STATE_DATA_UNAVAILABLE) {
                snprintf(out, out_cap, "缓存 %s · 暂无新行情", hhmm);
            } else {
                snprintf(out, out_cap, "最近获取 %s", hhmm);
            }
        } else {
            snprintf(out, out_cap, "最近获取 --:--");
        }
        return;
    }

    switch (snap->state) {
    case MARKET_STATE_WAITING_FOR_WIFI:
        snprintf(out, out_cap, "等待 Wi-Fi 联网");
        break;
    case MARKET_STATE_CONNECTING:
        snprintf(out, out_cap, "正在获取行情...");
        break;
    case MARKET_STATE_AUTH_ERROR:
        snprintf(out, out_cap, "Token 认证失败 (401)");
        break;
    case MARKET_STATE_PERMISSION_ERROR:
        snprintf(out, out_cap, "账号或市场权限不足 (403)");
        break;
    case MARKET_STATE_RATE_LIMITED:
        snprintf(out, out_cap, "请求频繁已限流 (429)");
        break;
    case MARKET_STATE_DATA_UNAVAILABLE:
        snprintf(out, out_cap, "上游暂无行情数据");
        break;
    case MARKET_STATE_NETWORK_ERROR:
        snprintf(out, out_cap, "网络或服务器异常");
        break;
    case MARKET_STATE_PARSE_ERROR:
        snprintf(out, out_cap, "行情数据解析异常");
        break;
    default:
        snprintf(out, out_cap, "最近获取 --:--");
        break;
    }
}

static void refresh_market_view(void)
{
    if (s_view == NULL) {
        return;
    }

    market_snapshot_t snap;
    market_service_get_snapshot(&snap);

    const char *name = (snap.quote.display_name[0] != '\0')
                           ? snap.quote.display_name
                           : DATABULL_DEFAULT_DISPLAY_NAME;
    const char *sym = (snap.quote.symbol[0] != '\0')
                          ? snap.quote.symbol
                          : DATABULL_DEFAULT_SYMBOL;

    if (s_first_paint || strcmp(s_last_name, name) != 0 || strcmp(s_last_sym, sym) != 0) {
        snprintf(s_last_name, sizeof(s_last_name), "%s", name);
        snprintf(s_last_sym, sizeof(s_last_sym), "%s", sym);
        lv_label_set_text(s_name_lbl, name);
        lv_label_set_text(s_sym_lbl, sym);
    }

    if (s_first_paint || snap.state != s_last_state) {
        s_last_state = snap.state;
        uint32_t dot_hex = market_state_dot_color(snap.state);
        lv_obj_set_style_bg_color(s_badge_dot, lv_color_hex(dot_hex), LV_PART_MAIN);
        lv_label_set_text(s_badge_lbl, market_state_badge_text(snap.state));
        lv_obj_set_style_text_color(s_badge_lbl, lv_color_hex(dot_hex), LV_PART_MAIN);
    }

    char price_buf[24] = "--.--";
    char delta_buf[40] = "--.--  --.--%";
    uint32_t delta_color = MARKET_COLOR_FLAT;

    if (snap.has_data) {
        if (!market_format_price(snap.quote.last_price, price_buf, sizeof(price_buf))) {
            snprintf(price_buf, sizeof(price_buf), "--.--");
        }
        if (!market_format_delta_pair(snap.quote.change_amount,
                                      snap.quote.change_percent,
                                      delta_buf, sizeof(delta_buf))) {
            snprintf(delta_buf, sizeof(delta_buf), "--.--  --.--%%");
        }
        delta_color = market_cn_color_hex(snap.quote.change_amount);
    }

    if (s_first_paint || strcmp(s_last_price, price_buf) != 0) {
        snprintf(s_last_price, sizeof(s_last_price), "%s", price_buf);
        const lv_font_t *pfont = (strlen(price_buf) >= 8U)
                                     ? ui_theme_font_num_56()
                                     : ui_theme_font_num_lg();
        lv_obj_set_style_text_font(s_price_lbl, pfont, LV_PART_MAIN);
        lv_label_set_text(s_price_lbl, price_buf);
    }

    if (s_first_paint || strcmp(s_last_delta, delta_buf) != 0) {
        snprintf(s_last_delta, sizeof(s_last_delta), "%s", delta_buf);
        lv_label_set_text(s_delta_lbl, delta_buf);
    }

    if (s_first_paint || delta_color != s_last_delta_color) {
        s_last_delta_color = delta_color;
        lv_obj_set_style_text_color(s_delta_lbl, lv_color_hex(delta_color), LV_PART_MAIN);
    }

    char meta_buf[48] = {0};
    format_meta_hint(&snap, meta_buf, sizeof(meta_buf));
    if (s_first_paint || strcmp(s_last_meta, meta_buf) != 0) {
        snprintf(s_last_meta, sizeof(s_last_meta), "%s", meta_buf);
        lv_label_set_text(s_meta_lbl, meta_buf);
    }

    s_first_paint = false;
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    refresh_market_view();
}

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
    lv_obj_set_style_pad_ver(s_card, 28, LV_PART_MAIN);

    /* 第一层：左上（36px 上证指数 + 24px 000001）+ 右上（状态点 + 状态词） */
    lv_obj_t *row1_left = lv_obj_create(s_card);
    lv_obj_remove_style_all(row1_left);
    make_static_nonclickable(row1_left);
    lv_obj_set_size(row1_left, 290, LV_SIZE_CONTENT);
    lv_obj_align(row1_left, LV_ALIGN_TOP_LEFT, 0, 2);
    lv_obj_set_flex_flow(row1_left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1_left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row1_left, 10, LV_PART_MAIN);

    s_name_lbl = lv_label_create(row1_left);
    lv_label_set_text(s_name_lbl, DATABULL_DEFAULT_DISPLAY_NAME);
    lv_obj_set_style_text_font(s_name_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_name_lbl, lv_color_hex(0xF5F3EC), LV_PART_MAIN);
    make_static_nonclickable(s_name_lbl);

    s_sym_lbl = lv_label_create(row1_left);
    lv_label_set_text(s_sym_lbl, DATABULL_DEFAULT_SYMBOL);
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
    lv_label_set_text(s_badge_lbl, "待联网");
    lv_obj_set_style_text_font(s_badge_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    make_static_nonclickable(s_badge_lbl);

    /* 第二层：屏幕中央大号等宽指数价格 */
    s_price_lbl = lv_label_create(s_card);
    lv_label_set_text(s_price_lbl, "--.--");
    lv_obj_set_style_text_font(s_price_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_price_lbl, lv_color_hex(0xF5F3EC), LV_PART_MAIN);
    lv_obj_set_width(s_price_lbl, 404);
    lv_obj_set_style_text_align(s_price_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_price_lbl, LV_ALIGN_CENTER, 0, -18);
    make_static_nonclickable(s_price_lbl);

    /* 第三层：指数价格下方居中涨跌额与涨跌幅 */
    s_delta_lbl = lv_label_create(s_card);
    lv_label_set_text(s_delta_lbl, "--.--  --.--%");
    lv_obj_set_style_text_font(s_delta_lbl, ui_theme_font_num_md(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_delta_lbl, lv_color_hex(MARKET_COLOR_FLAT), LV_PART_MAIN);
    lv_obj_set_width(s_delta_lbl, 404);
    lv_obj_set_style_text_align(s_delta_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_delta_lbl, LV_ALIGN_CENTER, 0, 60);
    make_static_nonclickable(s_delta_lbl);

    /* 底部紧凑最近获取时间 / 状态提示 */
    s_meta_lbl = lv_label_create(s_card);
    lv_label_set_text(s_meta_lbl, "最近获取 --:--");
    lv_obj_set_style_text_font(s_meta_lbl, ui_theme_font_meta(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_meta_lbl, lv_color_hex(0x8C9896), LV_PART_MAIN);
    lv_obj_set_width(s_meta_lbl, 404);
    lv_obj_set_style_text_align(s_meta_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_meta_lbl, LV_ALIGN_BOTTOM_MID, 0, -2);
    make_static_nonclickable(s_meta_lbl);

    refresh_market_view();

    s_timer = lv_timer_create(timer_cb, MKT_UI_POLL_MS, NULL);
    lv_timer_pause(s_timer);

    ESP_LOGI(TAG, "DataBull 三层股票行情页面已创建 (%s %s)",
             DATABULL_DEFAULT_DISPLAY_NAME, DATABULL_DEFAULT_SYMBOL);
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
    }
}

void ui_market_on_tap(int32_t x, int32_t y)
{
    (void)x;
    (void)y;
}
