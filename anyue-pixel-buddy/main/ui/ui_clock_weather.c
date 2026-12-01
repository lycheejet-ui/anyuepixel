/*
 * 时钟与天气桌面伴侣视图
 *
 * 视觉规范：
 *  - 深蓝黑底 (#0B1620) + 卡片 (#111F3D) + 悦先行品牌红 (#ED0006) + 科技青 (#22D3EE / #7CFFD6)。
 *  - 数字时间使用 Montserrat 48/32 清晰数字字体；中文城市名、日期、状态与天气描述使用 Noto Sans SC。
 *  - 小悦像素头像采用 2× 最近邻展开至 96×96 PSRAM 缓冲（#111F3D 底色），直接复用内置精灵表。
 *  - 绝不在 UI 任务中执行任何同步网络请求或 JSON 解析；仅读取快照与投递异步命令。
 */

#include "ui_clock_weather.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "board_rtc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "pet_anim_data.h"
#include "power_manager.h"
#include "time_sync.h"
#include "ui_fonts.h"
#include "ui_gesture.h"
#include "weather_service.h"

static const char *TAG = "ui_clock_weather";

#define CW_VIEW_TOP         0
#define CW_VIEW_H           480
#define CW_REFRESH_MS       1000U

#define CW_COLOR_BG         0x0B1620
#define CW_COLOR_CARD       0x111F3D
#define CW_COLOR_BORDER     0x1E3A5F
#define CW_COLOR_RED        0xED0006
#define CW_COLOR_CYAN       0x22D3EE
#define CW_COLOR_MINT       0x7CFFD6
#define CW_COLOR_AMBER      0xFFB020
#define CW_COLOR_TEXT       0xF8FAFC
#define CW_COLOR_SUB        0xCBD5E1
#define CW_COLOR_MUTED      0x94A3B8

#define CW_AVATAR_SCALE     2U
#define CW_AVATAR_SIZE      (PET_CELL * CW_AVATAR_SCALE) /* 96x96 */
#define CW_AVATAR_BYTES     (CW_AVATAR_SIZE * CW_AVATAR_SIZE * 2U)

extern const uint8_t xiaoyue_sheet_start[] asm("_binary_xiaoyue_sheet_bin_start");
extern const uint8_t xiaoyue_sheet_end[] asm("_binary_xiaoyue_sheet_bin_end");

typedef struct {
    const char *id;
    const char *zh_name;
} city_preset_t;

static const city_preset_t k_cities[] = {
    { "guangzhou", "广州" },
    { "shenzhen",  "深圳" },
    { "beijing",   "北京" },
    { "shanghai",  "上海" },
    { "hangzhou",  "杭州" },
    { "chengdu",   "成都" },
    { "wuhan",     "武汉" },
    { "hongkong",  "香港" },
};

static const char *const k_weekdays[] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"
};

static lv_obj_t *s_view;
static lv_timer_t *s_timer;

static lv_obj_t *s_city_btn_lbl;
static lv_obj_t *s_time_lbl;
static lv_obj_t *s_sec_lbl;
static lv_obj_t *s_date_lbl;
static lv_obj_t *s_time_src_lbl;
static lv_obj_t *s_avatar_img;

static lv_obj_t *s_icon_badge;
static lv_obj_t *s_icon_lbl;
static lv_obj_t *s_temp_lbl;
static lv_obj_t *s_temp_unit_lbl;
static lv_obj_t *s_cond_lbl;
static lv_obj_t *s_feels_lbl;
static lv_obj_t *s_hum_lbl;
static lv_obj_t *s_updated_lbl;
static lv_obj_t *s_status_lbl;

static lv_obj_t *s_city_modal;
static lv_obj_t *s_city_btns[sizeof(k_cities) / sizeof(k_cities[0])];

static uint16_t *s_avatar_buf;
static const uint8_t *s_sheet;
static uint8_t s_last_cell = 0xFFU;
static uint16_t s_anim_step;
static lv_image_dsc_t s_avatar_dsc = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .flags = 0,
        .w = CW_AVATAR_SIZE,
        .h = CW_AVATAR_SIZE,
        .stride = CW_AVATAR_SIZE * 2,
        .reserved_2 = 0,
    },
    .data_size = CW_AVATAR_BYTES,
    .data = NULL,
};

/* ------------------------------------------------------------------ */
/* 小悦 2× 像素头像渲染                                                */
/* ------------------------------------------------------------------ */

static inline uint16_t pack_rgb565(uint32_t r, uint32_t g, uint32_t b)
{
    return (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

static void render_avatar_cell(uint8_t cell)
{
    if (s_avatar_buf == NULL || s_sheet == NULL || s_avatar_img == NULL || cell == s_last_cell) {
        return;
    }
    s_last_cell = cell;

    const int cell_x = (cell % PET_COLS) * PET_CELL;
    const int cell_y = (cell / PET_COLS) * PET_CELL;
    const uint8_t *cell_src = s_sheet + ((size_t)cell_y * PET_SHEET_W + (size_t)cell_x) * 4U;

    /* 混合到卡片背景色 #111F3D */
    const uint16_t bg = pack_rgb565(0x11, 0x1F, 0x3D);

    for (int y = 0; y < CW_AVATAR_SIZE; y++) {
        const uint8_t *src_row = cell_src + (size_t)(y / CW_AVATAR_SCALE) * PET_SHEET_W * 4U;
        uint16_t *dst_row = s_avatar_buf + (size_t)y * CW_AVATAR_SIZE;

        for (int x = 0; x < CW_AVATAR_SIZE; x++) {
            const uint8_t *p = src_row + (size_t)(x / CW_AVATAR_SCALE) * 4U;
            uint32_t a = p[3];
            if (a == 0U) {
                dst_row[x] = bg;
            } else if (a == 255U) {
                dst_row[x] = pack_rgb565(p[2], p[1], p[0]);
            } else {
                uint32_t inv = 255U - a;
                uint32_t r = ((uint32_t)p[2] * a + 0x11U * inv) / 255U;
                uint32_t g = ((uint32_t)p[1] * a + 0x1FU * inv) / 255U;
                uint32_t b = ((uint32_t)p[0] * a + 0x3DU * inv) / 255U;
                dst_row[x] = pack_rgb565(r, g, b);
            }
        }
    }

    lv_obj_invalidate(s_avatar_img);
}

static pet_anim_id_t pick_avatar_anim(const weather_snapshot_t *w)
{
    if (w->status == WEATHER_STATUS_OFFLINE) {
        return PET_ANIM_SLEEPY;
    }
    if (w->status == WEATHER_STATUS_ERROR) {
        return PET_ANIM_SURPRISED;
    }
    if (w->has_data) {
        if (strncmp(w->data.icon, "01", 2) == 0) {
            return PET_ANIM_HAPPY;
        }
        if (strncmp(w->data.icon, "09", 2) == 0 ||
            strncmp(w->data.icon, "10", 2) == 0 ||
            strncmp(w->data.icon, "11", 2) == 0) {
            return PET_ANIM_CURIOUS;
        }
    }
    return PET_ANIM_IDLE;
}

/* ------------------------------------------------------------------ */
/* 天气代码与城市名称映射                                              */
/* ------------------------------------------------------------------ */

static const char *lookup_city_zh(const char *city_id)
{
    for (size_t i = 0; i < sizeof(k_cities) / sizeof(k_cities[0]); i++) {
        if (strcmp(k_cities[i].id, city_id) == 0) {
            return k_cities[i].zh_name;
        }
    }
    return city_id;
}

static void map_owm_icon(const char *icon, const char **out_text, uint32_t *out_color)
{
    *out_text = "--";
    *out_color = CW_COLOR_BORDER;

    if (icon == NULL || icon[0] == '\0') {
        return;
    }

    if (strncmp(icon, "01", 2) == 0) {
        *out_text = "晴";
        *out_color = 0xD97706;
    } else if (strncmp(icon, "02", 2) == 0) {
        *out_text = "少云";
        *out_color = 0x0E7490;
    } else if (strncmp(icon, "03", 2) == 0 || strncmp(icon, "04", 2) == 0) {
        *out_text = "多云";
        *out_color = 0x1E3A5F;
    } else if (strncmp(icon, "09", 2) == 0 || strncmp(icon, "10", 2) == 0) {
        *out_text = "雨";
        *out_color = 0x0284C7;
    } else if (strncmp(icon, "11", 2) == 0) {
        *out_text = "雷雨";
        *out_color = CW_COLOR_RED;
    } else if (strncmp(icon, "13", 2) == 0) {
        *out_text = "雪";
        *out_color = 0x334155;
    } else if (strncmp(icon, "50", 2) == 0) {
        *out_text = "雾霾";
        *out_color = 0x475569;
    } else {
        *out_text = "天气";
        *out_color = 0x1E3A5F;
    }
}

/* ------------------------------------------------------------------ */
/* 视图刷新                                                            */
/* ------------------------------------------------------------------ */

static void refresh_clock_section(void)
{
    if (!time_sync_is_valid()) {
        struct tm rtc_tm = {0};
        bool rtc_ok = false;
        bool rtc_err = board_rtc_is_ready() &&
                       (board_rtc_get_time(&rtc_tm, &rtc_ok) != ESP_OK);

        lv_label_set_text(s_time_lbl, "--:--");
        lv_label_set_text(s_sec_lbl, "");
        lv_label_set_text(s_date_lbl, "时间未同步（等待校时）");
        lv_obj_set_style_text_color(s_date_lbl, lv_color_hex(CW_COLOR_AMBER), LV_PART_MAIN);
        lv_label_set_text(s_time_src_lbl, rtc_err ? "RTC 读取异常" : "RTC 未校准 · 等待 SNTP");
        lv_obj_set_style_text_color(s_time_src_lbl, lv_color_hex(CW_COLOR_AMBER), LV_PART_MAIN);
        return;
    }

    struct tm local = {0};
    (void)time_sync_get_local(&local);

    lv_label_set_text_fmt(s_time_lbl, "%02d:%02d", local.tm_hour, local.tm_min);
    lv_label_set_text_fmt(s_sec_lbl, ":%02d", local.tm_sec);
    lv_obj_align_to(s_sec_lbl, s_time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 8, -8);

    int wday = (local.tm_wday >= 0 && local.tm_wday <= 6) ? local.tm_wday : 0;
    lv_label_set_text_fmt(s_date_lbl, "%04d年%02d月%02d日  %s",
                          local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                          k_weekdays[wday]);
    lv_obj_set_style_text_color(s_date_lbl, lv_color_hex(CW_COLOR_SUB), LV_PART_MAIN);

    time_sync_status_t ts = {0};
    time_sync_get_status(&ts);
    if (ts.state == TIME_SYNC_STATE_SYNCED) {
        lv_label_set_text(s_time_src_lbl, "SNTP 已同步 · CST-8");
        lv_obj_set_style_text_color(s_time_src_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
    } else if (ts.rtc_restored) {
        lv_label_set_text(s_time_src_lbl, "RTC 本地走时 · CST-8");
        lv_obj_set_style_text_color(s_time_src_lbl, lv_color_hex(CW_COLOR_MUTED), LV_PART_MAIN);
    } else {
        lv_label_set_text(s_time_src_lbl, "系统走时 · CST-8");
        lv_obj_set_style_text_color(s_time_src_lbl, lv_color_hex(CW_COLOR_MUTED), LV_PART_MAIN);
    }
}

static const char *error_text_for_weather(weather_err_t err)
{
    switch (err) {
    case WEATHER_ERR_TLS:          return "证书错误";
    case WEATHER_ERR_INVALID_CITY: return "城市无效";
    case WEATHER_ERR_HTTP_4XX:     return "请求错误";
    case WEATHER_ERR_HTTP_5XX:     return "服务异常";
    case WEATHER_ERR_PARSE:        return "解析异常";
    case WEATHER_ERR_UNCONFIGURED: return "未配置网关";
    case WEATHER_ERR_OFFLINE:      return "网络断开";
    default:                       return "获取失败";
    }
}

static void refresh_weather_section(const weather_snapshot_t *snap)
{
    const char *display_city = (snap->has_data && snap->data.city_name[0] != '\0')
        ? snap->data.city_name
        : lookup_city_zh(snap->city_id);
    lv_label_set_text_fmt(s_city_btn_lbl, "%s ▼", display_city);

    if (snap->has_data) {
        const char *badge_txt = NULL;
        uint32_t badge_col = CW_COLOR_BORDER;
        map_owm_icon(snap->data.icon, &badge_txt, &badge_col);
        lv_label_set_text(s_icon_lbl, badge_txt);
        lv_obj_set_style_bg_color(s_icon_badge, lv_color_hex(badge_col), LV_PART_MAIN);

        lv_label_set_text_fmt(s_temp_lbl, "%d", (int)snap->data.temp_c);
        lv_label_set_text(s_temp_unit_lbl, "℃");
        lv_obj_align_to(s_temp_unit_lbl, s_temp_lbl, LV_ALIGN_OUT_RIGHT_TOP, 4, 4);
        lv_label_set_text(s_cond_lbl, snap->data.condition);
        lv_label_set_text_fmt(s_feels_lbl, "体感 %d℃", (int)snap->data.feels_like_c);
        lv_label_set_text_fmt(s_hum_lbl, "湿度 %u%%", (unsigned)snap->data.humidity_pct);

        if (snap->data.updated_at >= WEATHER_VALID_EPOCH_MIN) {
            time_t ts = (time_t)snap->data.updated_at;
            struct tm utm = {0};
            localtime_r(&ts, &utm);
            lv_label_set_text_fmt(s_updated_lbl, "更新 %02d:%02d", utm.tm_hour, utm.tm_min);
        } else {
            lv_label_set_text(s_updated_lbl, "更新 --:--");
        }
    } else {
        lv_label_set_text(s_icon_lbl, "--");
        lv_obj_set_style_bg_color(s_icon_badge, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
        lv_label_set_text(s_temp_lbl, "--");
        lv_label_set_text(s_temp_unit_lbl, "℃");
        lv_obj_align_to(s_temp_unit_lbl, s_temp_lbl, LV_ALIGN_OUT_RIGHT_TOP, 4, 4);
        lv_label_set_text(s_cond_lbl, "暂无天气数据");
        lv_label_set_text(s_feels_lbl, "体感 --℃");
        lv_label_set_text(s_hum_lbl, "湿度 --%");
        lv_label_set_text(s_updated_lbl, "更新 --:--");
    }

    switch (snap->status) {
    case WEATHER_STATUS_OK:
        lv_label_set_text(s_status_lbl, "实时");
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
        break;
    case WEATHER_STATUS_STALE:
        lv_label_set_text(s_status_lbl, "数据已过期");
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_AMBER), LV_PART_MAIN);
        break;
    case WEATHER_STATUS_OFFLINE:
        if (snap->has_data && snap->stale) {
            lv_label_set_text(s_status_lbl, "离线 · 缓存已过期");
        } else if (snap->has_data) {
            lv_label_set_text(s_status_lbl, "离线 · 缓存");
        } else {
            lv_label_set_text(s_status_lbl, "离线 · 无数据");
        }
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_AMBER), LV_PART_MAIN);
        break;
    case WEATHER_STATUS_UNCONFIGURED:
        lv_label_set_text(s_status_lbl, "未配置网关");
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_MUTED), LV_PART_MAIN);
        break;
    case WEATHER_STATUS_LOADING:
        lv_label_set_text(s_status_lbl, "正在获取...");
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
        break;
    case WEATHER_STATUS_ERROR:
    default:
        lv_label_set_text(s_status_lbl, error_text_for_weather(snap->last_err));
        lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_RED), LV_PART_MAIN);
        break;
    }
}

static void refresh_all(void)
{
    refresh_clock_section();

    weather_snapshot_t w = {0};
    weather_service_get_snapshot(&w);
    refresh_weather_section(&w);

    pet_anim_id_t anim = pick_avatar_anim(&w);
    const pet_anim_def_t *def = &pet_anims[anim];
    if (def->count > 0U) {
        uint16_t idx = s_anim_step % def->count;
        render_avatar_cell(def->steps[idx].cell);
        s_anim_step++;
    }
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    refresh_all();
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

static void on_refresh_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        power_manager_notify_activity();
        esp_err_t err = weather_service_request_refresh();
        ESP_LOGI(TAG, "用户点击手动刷新天气 (%s)", esp_err_to_name(err));
        refresh_all();
    }
}

static void sync_city_modal_selection(const char *cur_city)
{
    size_t count = sizeof(k_cities) / sizeof(k_cities[0]);
    for (size_t i = 0; i < count; i++) {
        if (s_city_btns[i] == NULL) {
            continue;
        }
        bool selected = (cur_city != NULL) && (strcmp(k_cities[i].id, cur_city) == 0);
        lv_obj_set_style_border_color(
            s_city_btns[i],
            lv_color_hex(selected ? CW_COLOR_CYAN : CW_COLOR_BORDER),
            LV_PART_MAIN);
        lv_obj_set_style_bg_color(
            s_city_btns[i],
            lv_color_hex(selected ? 0x162B4D : CW_COLOR_CARD),
            LV_PART_MAIN);
    }
}

static void on_city_btn_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED || s_city_modal == NULL) {
        return;
    }
    power_manager_notify_activity();
    weather_snapshot_t snap = {0};
    weather_service_get_snapshot(&snap);
    sync_city_modal_selection(snap.city_id);
    ui_gesture_set_locked(true);
    lv_obj_set_hidden(s_city_modal, false);
    lv_obj_move_foreground(s_city_modal);
}

static void on_city_cancel_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_city_modal != NULL) {
        lv_obj_set_hidden(s_city_modal, true);
        ui_gesture_set_locked(false);
    }
}

static void on_city_option_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    int count = (int)(sizeof(k_cities) / sizeof(k_cities[0]));
    if (idx >= 0 && idx < count) {
        power_manager_notify_activity();
        (void)weather_service_set_city(k_cities[idx].id);
        ESP_LOGI(TAG, "切换天气城市：%s (%s)", k_cities[idx].zh_name, k_cities[idx].id);
        refresh_all();
    }
    if (s_city_modal != NULL) {
        lv_obj_set_hidden(s_city_modal, true);
    }
    ui_gesture_set_locked(false);
}

/* ------------------------------------------------------------------ */
/* UI 构建                                                             */
/* ------------------------------------------------------------------ */

static lv_obj_t *create_card(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(CW_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(card, 14, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 14, LV_PART_MAIN);
    return card;
}

static void build_city_modal(lv_obj_t *screen_parent)
{
    s_city_modal = lv_obj_create(screen_parent);
    lv_obj_set_scrollable(s_city_modal, false);
    lv_obj_set_size(s_city_modal, 480, 480);
    lv_obj_set_pos(s_city_modal, 0, 0);
    lv_obj_set_style_bg_color(s_city_modal, lv_color_hex(CW_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_city_modal, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_city_modal, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_city_modal, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_city_modal, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_city_modal, true);

    lv_obj_t *hdr = lv_obj_create(s_city_modal);
    lv_obj_set_scrollable(hdr, false);
    lv_obj_set_size(hdr, 480, 56);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(CW_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(hdr, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(hdr, 0, LV_PART_MAIN);

    lv_obj_t *cancel = lv_button_create(hdr);
    lv_obj_set_size(cancel, 92, 38);
    lv_obj_align(cancel, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_set_style_bg_color(cancel, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(cancel, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(cancel, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(cancel, on_city_cancel_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *cancel_lbl = lv_label_create(cancel);
    lv_label_set_text(cancel_lbl, "取消");
    lv_obj_set_style_text_font(cancel_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(cancel_lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_center(cancel_lbl);

    lv_obj_t *title = lv_label_create(hdr);
    lv_label_set_text(title, "城市选择");
    lv_obj_set_style_text_font(title, ui_font_title_22(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_CENTER, 24, 0);

    size_t count = sizeof(k_cities) / sizeof(k_cities[0]);
    for (size_t i = 0; i < count; i++) {
        int col = (int)(i % 2U);
        int row = (int)(i / 2U);
        lv_obj_t *btn = lv_button_create(s_city_modal);
        lv_obj_set_size(btn, 210, 74);
        lv_obj_set_pos(btn, 22 + col * 226, 84 + row * 90);
        lv_obj_set_style_bg_color(btn, lv_color_hex(CW_COLOR_CARD), LV_PART_MAIN);
        lv_obj_set_style_radius(btn, 12, LV_PART_MAIN);
        lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(btn, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
        lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
        lv_obj_add_event_cb(btn, on_city_option_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, k_cities[i].zh_name);
        lv_obj_set_style_text_font(lbl, ui_font_title_22(), LV_PART_MAIN);
        lv_obj_set_style_text_color(lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
        lv_obj_center(lbl);

        s_city_btns[i] = btn;
    }
}

void ui_clock_weather_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    size_t sheet_size = (size_t)(xiaoyue_sheet_end - xiaoyue_sheet_start);
    if (sheet_size >= (size_t)PET_SHEET_W * PET_SHEET_H * 4U) {
        s_sheet = xiaoyue_sheet_start;
        s_avatar_buf = heap_caps_malloc(CW_AVATAR_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_avatar_buf != NULL) {
            s_avatar_dsc.data = (const uint8_t *)s_avatar_buf;
        }
    }

    s_view = lv_obj_create(parent);
    lv_obj_set_scrollable(s_view, false);
    lv_obj_set_size(s_view, 480, CW_VIEW_H);
    lv_obj_set_pos(s_view, 0, CW_VIEW_TOP);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(CW_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);

    /* 1. 品牌与城市选择栏 */
    lv_obj_t *red_bar = lv_obj_create(s_view);
    lv_obj_remove_style_all(red_bar);
    lv_obj_set_pos(red_bar, 16, 12);
    lv_obj_set_size(red_bar, 5, 22);
    lv_obj_set_style_bg_color(red_bar, lv_color_hex(CW_COLOR_RED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(red_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(red_bar, 2, LV_PART_MAIN);

    lv_obj_t *brand_lbl = lv_label_create(s_view);
    lv_label_set_text(brand_lbl, "悦先行");
    lv_obj_set_style_text_font(brand_lbl, ui_font_title_22(), LV_PART_MAIN);
    lv_obj_set_style_text_color(brand_lbl, lv_color_hex(0xF0F5FA), LV_PART_MAIN);
    lv_obj_set_pos(brand_lbl, 28, 10);

    lv_obj_t *sub_brand = lv_label_create(s_view);
    lv_label_set_text(sub_brand, "ANYUE");
    lv_obj_set_style_text_font(sub_brand, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(sub_brand, lv_color_hex(0x64748B), LV_PART_MAIN);
    lv_obj_set_pos(sub_brand, 106, 16);

    lv_obj_t *city_btn = lv_button_create(s_view);
    lv_obj_set_size(city_btn, 144, 34);
    lv_obj_align(city_btn, LV_ALIGN_TOP_RIGHT, -16, 6);
    lv_obj_set_style_bg_color(city_btn, lv_color_hex(CW_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_radius(city_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_border_width(city_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(city_btn, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_shadow_width(city_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(city_btn, on_city_btn_clicked, LV_EVENT_CLICKED, NULL);

    s_city_btn_lbl = lv_label_create(city_btn);
    lv_label_set_text(s_city_btn_lbl, "广州 ▼");
    lv_obj_set_style_text_font(s_city_btn_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_city_btn_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
    lv_obj_center(s_city_btn_lbl);

    /* 2. 主时钟 + 小悦伴侣卡片 */
    lv_obj_t *clock_card = create_card(s_view, 16, 48, 448, 136);

    s_time_lbl = lv_label_create(clock_card);
    lv_label_set_text(s_time_lbl, "--:--");
    lv_obj_set_style_text_font(s_time_lbl, ui_font_clock_48(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_time_lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_set_pos(s_time_lbl, 2, -2);

    s_sec_lbl = lv_label_create(clock_card);
    lv_label_set_text(s_sec_lbl, "");
    lv_obj_set_style_text_font(s_sec_lbl, &lv_font_montserrat_22, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_sec_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
    lv_obj_align_to(s_sec_lbl, s_time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 8, -8);

    s_date_lbl = lv_label_create(clock_card);
    lv_label_set_text(s_date_lbl, "时间未同步（等待校时）");
    lv_obj_set_style_text_font(s_date_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_date_lbl, lv_color_hex(CW_COLOR_AMBER), LV_PART_MAIN);
    lv_obj_set_pos(s_date_lbl, 2, 58);

    s_time_src_lbl = lv_label_create(clock_card);
    lv_label_set_text(s_time_src_lbl, "等待 SNTP");
    lv_obj_set_style_text_font(s_time_src_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_time_src_lbl, lv_color_hex(CW_COLOR_MUTED), LV_PART_MAIN);
    lv_obj_set_pos(s_time_src_lbl, 2, 84);

    if (s_avatar_buf != NULL) {
        s_avatar_img = lv_image_create(clock_card);
        lv_image_set_src(s_avatar_img, &s_avatar_dsc);
        lv_obj_set_size(s_avatar_img, CW_AVATAR_SIZE, CW_AVATAR_SIZE);
        lv_obj_align(s_avatar_img, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_clickable(s_avatar_img, false);
    }

    /* 3. 天气详情卡片 */
    lv_obj_t *weather_card = create_card(s_view, 16, 194, 448, 174);

    s_icon_badge = lv_obj_create(weather_card);
    lv_obj_set_scrollable(s_icon_badge, false);
    lv_obj_set_pos(s_icon_badge, 0, 4);
    lv_obj_set_size(s_icon_badge, 66, 32);
    lv_obj_set_style_bg_color(s_icon_badge, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_icon_badge, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_icon_badge, 8, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_icon_badge, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_icon_badge, 0, LV_PART_MAIN);

    s_icon_lbl = lv_label_create(s_icon_badge);
    lv_label_set_text(s_icon_lbl, "--");
    lv_obj_set_style_text_font(s_icon_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_icon_lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_center(s_icon_lbl);

    s_temp_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_temp_lbl, "--");
    lv_obj_set_style_text_font(s_temp_lbl, ui_font_num_32(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_temp_lbl, lv_color_hex(CW_COLOR_MINT), LV_PART_MAIN);
    lv_obj_set_pos(s_temp_lbl, 80, 0);

    s_temp_unit_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_temp_unit_lbl, "℃");
    lv_obj_set_style_text_font(s_temp_unit_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_temp_unit_lbl, lv_color_hex(CW_COLOR_MINT), LV_PART_MAIN);
    lv_obj_align_to(s_temp_unit_lbl, s_temp_lbl, LV_ALIGN_OUT_RIGHT_TOP, 4, 4);

    s_cond_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_cond_lbl, "暂无天气数据");
    lv_obj_set_style_text_font(s_cond_lbl, ui_font_title_22(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_cond_lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_set_pos(s_cond_lbl, 2, 52);

    s_feels_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_feels_lbl, "体感 --℃");
    lv_obj_set_style_text_font(s_feels_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_feels_lbl, lv_color_hex(CW_COLOR_SUB), LV_PART_MAIN);
    lv_obj_align(s_feels_lbl, LV_ALIGN_TOP_RIGHT, 0, 0);

    s_hum_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_hum_lbl, "湿度 --%");
    lv_obj_set_style_text_font(s_hum_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_hum_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
    lv_obj_align(s_hum_lbl, LV_ALIGN_TOP_RIGHT, 0, 28);

    lv_obj_t *ref_btn = lv_button_create(weather_card);
    lv_obj_set_size(ref_btn, 88, 34);
    lv_obj_align(ref_btn, LV_ALIGN_TOP_RIGHT, 0, 62);
    lv_obj_set_style_bg_color(ref_btn, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(ref_btn, 8, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(ref_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(ref_btn, on_refresh_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ref_lbl = lv_label_create(ref_btn);
    lv_label_set_text(ref_lbl, "刷新");
    lv_obj_set_style_text_font(ref_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(ref_lbl, lv_color_hex(CW_COLOR_TEXT), LV_PART_MAIN);
    lv_obj_center(ref_lbl);

    lv_obj_t *div = lv_obj_create(weather_card);
    lv_obj_remove_style_all(div);
    lv_obj_set_pos(div, 0, 108);
    lv_obj_set_size(div, 420, 1);
    lv_obj_set_style_bg_color(div, lv_color_hex(CW_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, LV_PART_MAIN);

    s_updated_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_updated_lbl, "更新 --:--");
    lv_obj_set_style_text_font(s_updated_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_updated_lbl, lv_color_hex(CW_COLOR_MUTED), LV_PART_MAIN);
    lv_obj_align(s_updated_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 2);

    s_status_lbl = lv_label_create(weather_card);
    lv_label_set_text(s_status_lbl, "正在获取...");
    lv_obj_set_style_text_font(s_status_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_status_lbl, lv_color_hex(CW_COLOR_CYAN), LV_PART_MAIN);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_RIGHT, 0, 2);

    build_city_modal(lv_screen_active());

    s_timer = lv_timer_create(timer_cb, CW_REFRESH_MS, NULL);
    lv_timer_pause(s_timer);
    ESP_LOGI(TAG, "时钟与天气视图已创建");
}

void ui_clock_weather_set_active(bool active)
{
    if (s_view == NULL) {
        return;
    }

    if (active) {
        refresh_all();
        if (s_timer != NULL) {
            lv_timer_resume(s_timer);
        }
    } else {
        if (s_timer != NULL) {
            lv_timer_pause(s_timer);
        }
        if (s_city_modal != NULL && !lv_obj_is_hidden(s_city_modal)) {
            lv_obj_set_hidden(s_city_modal, true);
            ui_gesture_set_locked(false);
        }
    }
}
