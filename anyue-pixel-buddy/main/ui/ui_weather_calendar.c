/*
 * Weather & Calendar 双模式全屏模块视图
 *
 * 严格遵循 WEATHER_CALENDAR_SPEC.md：
 *  - 全屏 480×480 #0B1620 底，居中 464×464 圆角卡片（radius=44），无湿度/风速/气压等杂项。
 *  - Weather 默认态：7 态动态渐变 + 四层精简布局（城市与状态 / 大字温度 / 几何气象图标与短词 / 最高最低温）。
 *  - Calendar 态：深墨青底 + 香槟金点缀，公历、星期、1900-2100 离线农历、权威宜忌（未同步不伪造）。
 *  - 同屏单击以 180 ms 轻柔位移过渡切换模式；全局横滑/上滑手势由 ui_gesture 隔离，互不误触。
 */

#include "ui_weather_calendar.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "api_client.h"
#include "calendar_logic.h"
#include "settings_store.h"
#include "calendar_service.h"
#include "esp_log.h"
#include "time_sync.h"
#include "ui_theme.h"
#include "weather_cities.h"
#include "weather_logic.h"
#include "weather_service.h"

static const char *TAG = "ui_wc";

#define WC_VIEW_SIZE      480
#define WC_CARD_SIZE      464
#define WC_REFRESH_MS     1000U
#define WC_SWITCH_ANIM_MS 180U

typedef enum {
    WC_MODE_WEATHER = 0,
    WC_MODE_CALENDAR = 1,
} wc_mode_t;

typedef struct {
    uint32_t grad_top;
    uint32_t grad_bottom;
    uint32_t accent_text;
    uint32_t sub_text;
} wc_weather_palette_t;

static const wc_weather_palette_t k_weather_palettes[WEATHER_THEME_COUNT] = {
    [WEATHER_THEME_SUNNY]    = { 0x1E74CFU, 0x7A4914U, 0xFAF7F0U, 0xFFF3DCU },
    [WEATHER_THEME_CLOUDY]   = { 0x33587AU, 0x3D5870U, 0xFAF7F0U, 0xE6EEF5U },
    [WEATHER_THEME_OVERCAST] = { 0x2B3D4BU, 0x2F4350U, 0xFAF7F0U, 0xD5E0E6U },
    [WEATHER_THEME_RAINY]    = { 0x0F2B46U, 0x2C6F7FU, 0xFAF7F0U, 0xCBE2ECU },
    [WEATHER_THEME_THUNDER]  = { 0x1B1E42U, 0x4B5680U, 0xFAF7F0U, 0xDDDFF0U },
    [WEATHER_THEME_SNOWY]    = { 0x274D6EU, 0x2D5574U, 0xFAF7F0U, 0xE8F3FAU },
    [WEATHER_THEME_NIGHT]    = { 0x0D1538U, 0x3B2D66U, 0xFAF7F0U, 0xCFD4F0U },
};

static lv_obj_t *s_view;
static lv_timer_t *s_timer;
static wc_mode_t s_mode = WC_MODE_WEATHER;

/* Weather 容器与控件 */
static lv_obj_t *s_weather_card;
static lv_obj_t *s_w_city_pill;
static lv_obj_t *s_w_city_lbl;
static lv_obj_t *s_w_status_pill;
static lv_obj_t *s_w_status_lbl;
static lv_obj_t *s_w_temp_lbl;
static lv_obj_t *s_w_deg_lbl;
static lv_obj_t *s_w_cond_lbl;
static lv_obj_t *s_w_hum_lbl;
static lv_obj_t *s_w_pm25_lbl;
static lv_obj_t *s_w_updated_lbl;

/* 城市选择双分组浮层 */
static lv_obj_t *s_city_overlay;
static lv_obj_t *s_city_tab_prd;
static lv_obj_t *s_city_tab_major;
static lv_obj_t *s_city_list;
static weather_city_group_t s_picker_group = WEATHER_CITY_GROUP_PRD;
static char s_picker_selected_id[32] = "guangzhou";

/* 自定义几何天气图标部件 */
static lv_obj_t *s_ico_sun;
static lv_obj_t *s_ico_moon;
static lv_obj_t *s_ico_moon_cut;
static lv_obj_t *s_ico_cloud_bump;
static lv_obj_t *s_ico_cloud_base;
static lv_obj_t *s_ico_fx[3];

/* Calendar 容器与控件 */
static lv_obj_t *s_cal_card;
static lv_obj_t *s_c_year_lbl;
static lv_obj_t *s_c_clock_lbl;
static lv_obj_t *s_c_ampm_lbl;
static lv_obj_t *s_c_date_lbl;
static lv_obj_t *s_c_date_row;
static lv_obj_t *s_c_month_lbl;
static lv_obj_t *s_c_day_lbl;
static lv_obj_t *s_c_date_suffix_m;
static lv_obj_t *s_c_date_suffix_d;
static lv_obj_t *s_c_week_lbl;
static lv_obj_t *s_c_lunar_lbl;
static lv_obj_t *s_c_yi_row;
static lv_obj_t *s_c_yi_lbl;
static lv_obj_t *s_c_ji_row;
static lv_obj_t *s_c_ji_lbl;
static lv_obj_t *s_c_fallback_lbl;

static weather_theme_id_t s_last_theme = WEATHER_THEME_COUNT;
static int s_last_year = -1;
static int s_last_yday = -1;
static bool s_last_time_valid = false;

static void make_static_nonclickable(lv_obj_t *obj)
{
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
}

static void anim_set_y_cb(void *var, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)var, v);
}

static void apply_weather_icon(weather_theme_id_t theme, uint32_t grad_top)
{
    bool show_sun = (theme == WEATHER_THEME_SUNNY || theme == WEATHER_THEME_CLOUDY);
    bool show_moon = (theme == WEATHER_THEME_NIGHT);
    bool show_cloud = (theme != WEATHER_THEME_SUNNY && theme != WEATHER_THEME_NIGHT);
    bool show_fx = (theme == WEATHER_THEME_RAINY ||
                    theme == WEATHER_THEME_THUNDER ||
                    theme == WEATHER_THEME_SNOWY);

    lv_obj_set_hidden(s_ico_sun, !show_sun);
    lv_obj_set_hidden(s_ico_moon, !show_moon);
    lv_obj_set_hidden(s_ico_moon_cut, !show_moon);
    lv_obj_set_hidden(s_ico_cloud_bump, !show_cloud);
    lv_obj_set_hidden(s_ico_cloud_base, !show_cloud);

    if (show_sun) {
        if (theme == WEATHER_THEME_SUNNY) {
            lv_obj_set_size(s_ico_sun, 34, 34);
            lv_obj_set_style_radius(s_ico_sun, 17, LV_PART_MAIN);
            lv_obj_set_pos(s_ico_sun, 10, 10);
        } else {
            lv_obj_set_size(s_ico_sun, 22, 22);
            lv_obj_set_style_radius(s_ico_sun, 11, LV_PART_MAIN);
            lv_obj_set_pos(s_ico_sun, 26, 4);
        }
    }

    if (show_moon) {
        lv_obj_set_style_bg_color(s_ico_moon_cut, lv_color_hex(grad_top), LV_PART_MAIN);
    }

    if (show_cloud) {
        uint32_t cloud_hex = (theme == WEATHER_THEME_OVERCAST || theme == WEATHER_THEME_THUNDER)
                                 ? 0xDCE5EEU
                                 : 0xFFFFFFU;
        lv_obj_set_style_bg_color(s_ico_cloud_bump, lv_color_hex(cloud_hex), LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_ico_cloud_base, lv_color_hex(cloud_hex), LV_PART_MAIN);
    }

    for (int i = 0; i < 3; i++) {
        lv_obj_set_hidden(s_ico_fx[i], !show_fx);
        if (!show_fx) {
            continue;
        }
        if (theme == WEATHER_THEME_RAINY) {
            lv_obj_set_size(s_ico_fx[i], 4, 11);
            lv_obj_set_style_radius(s_ico_fx[i], 2, LV_PART_MAIN);
            lv_obj_set_style_bg_color(s_ico_fx[i], lv_color_hex(0x88E2FFU), LV_PART_MAIN);
            lv_obj_set_pos(s_ico_fx[i], 13 + i * 11, 41);
        } else if (theme == WEATHER_THEME_SNOWY) {
            lv_obj_set_size(s_ico_fx[i], 6, 6);
            lv_obj_set_style_radius(s_ico_fx[i], 3, LV_PART_MAIN);
            lv_obj_set_style_bg_color(s_ico_fx[i], lv_color_hex(0xEAF6FFU), LV_PART_MAIN);
            lv_obj_set_pos(s_ico_fx[i], 12 + i * 12, 42 + ((i == 1) ? 3 : 0));
        } else {
            /* 雷雨高亮微芒 */
            lv_obj_set_hidden(s_ico_fx[i], i > 1);
            lv_obj_set_size(s_ico_fx[i], (i == 0) ? 7 : 5, (i == 0) ? 10 : 9);
            lv_obj_set_style_radius(s_ico_fx[i], 2, LV_PART_MAIN);
            lv_obj_set_style_bg_color(s_ico_fx[i], lv_color_hex(0xFFD55AU), LV_PART_MAIN);
            lv_obj_set_pos(s_ico_fx[i], (i == 0) ? 23 : 20, (i == 0) ? 38 : 44);
        }
    }
}

static void apply_weather_theme(weather_theme_id_t theme)
{
    if ((int)theme < 0 || theme >= WEATHER_THEME_COUNT) {
        theme = WEATHER_THEME_CLOUDY;
    }
    if (theme == s_last_theme) {
        return;
    }
    s_last_theme = theme;

    const wc_weather_palette_t *pal = &k_weather_palettes[theme];
    lv_obj_set_style_bg_color(s_weather_card, lv_color_hex(pal->grad_top), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(s_weather_card, lv_color_hex(pal->grad_bottom), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_city_lbl, lv_color_hex(pal->accent_text), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_cond_lbl, lv_color_hex(pal->accent_text), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_hum_lbl, lv_color_hex(pal->sub_text), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_pm25_lbl, lv_color_hex(pal->sub_text), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_updated_lbl, lv_color_hex(pal->sub_text), LV_PART_MAIN);

    apply_weather_icon(theme, pal->grad_top);
}

static void refresh_weather(void)
{
    weather_snapshot_t snap;
    weather_service_get_snapshot(&snap);

    const weather_city_info_t *city = weather_city_find_by_id(snap.selected_city_id);
    if (city == NULL) {
        city = weather_city_default();
    }
    lv_label_set_text_fmt(s_w_city_lbl, "%s ▼", city->name_zh);

    weather_theme_id_t theme = snap.has_data
                                   ? weather_theme_from_description(snap.data.weather_text)
                                   : WEATHER_THEME_CLOUDY;
    apply_weather_theme(theme);

    if (snap.has_data) {
        lv_label_set_text_fmt(s_w_temp_lbl, "%d", (int)snap.data.temp_c_display);
        lv_label_set_text(s_w_cond_lbl, snap.data.weather_text);
        lv_label_set_text_fmt(s_w_hum_lbl, "湿度 %u%%", (unsigned)snap.data.humidity_pct);
        if (snap.data.has_pm25) {
            lv_label_set_text_fmt(s_w_pm25_lbl, "PM2.5 %d", (int)snap.data.pm25_display);
        } else {
            lv_label_set_text(s_w_pm25_lbl, "PM2.5 --");
        }
    } else {
        lv_label_set_text(s_w_temp_lbl, "--");
        if (snap.status == WEATHER_STATE_NOT_CONFIGURED) {
            lv_label_set_text(s_w_cond_lbl, "待配置");
        } else if (snap.status == WEATHER_STATE_OFFLINE_NO_DATA) {
            lv_label_set_text(s_w_cond_lbl, "未联网");
        } else if (snap.status == WEATHER_STATE_ERROR) {
            lv_label_set_text(s_w_cond_lbl,
                              (snap.last_err == WEATHER_ERR_QUOTA || snap.last_err == WEATHER_ERR_HTTP_429)
                                  ? "配额受限"
                                  : "获取失败");
        } else {
            lv_label_set_text(s_w_cond_lbl, "同步中");
        }
        lv_label_set_text(s_w_hum_lbl, "湿度 --");
        lv_label_set_text(s_w_pm25_lbl, "PM2.5 --");
    }

    const char *badge = NULL;
    uint32_t badge_color = UI_THEME_COLOR_AMBER;
    if (snap.status == WEATHER_STATE_NOT_CONFIGURED) {
        badge = "未配置";
    } else if (snap.status == WEATHER_STATE_OFFLINE_CACHED) {
        badge = "离线缓存";
    } else if (snap.status == WEATHER_STATE_OFFLINE_NO_DATA) {
        badge = "离线";
    } else if (snap.status == WEATHER_STATE_STALE) {
        badge = "已过期";
    } else if (snap.status == WEATHER_STATE_ERROR) {
        badge = (snap.last_err == WEATHER_ERR_QUOTA || snap.last_err == WEATHER_ERR_HTTP_429) ? "限流" : "异常";
        badge_color = 0xFF7B72U;
    } else if (snap.status == WEATHER_STATE_CONNECTING && snap.has_data) {
        badge = "同步中";
        badge_color = 0x8FD3FFU;
    }

    if (badge == NULL) {
        lv_obj_set_hidden(s_w_status_pill, true);
    } else {
        lv_label_set_text(s_w_status_lbl, badge);
        lv_obj_set_style_text_color(s_w_status_lbl, lv_color_hex(badge_color), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_w_status_pill, lv_color_hex(badge_color), LV_PART_MAIN);
        lv_obj_set_hidden(s_w_status_pill, false);
    }

    char hhmm[8] = {0};
    bool has_hhmm = snap.has_data &&
                    weather_format_hhmm_cst(snap.last_successful_fetch_utc, hhmm, sizeof(hhmm));
    if (snap.has_data) {
        if (snap.status == WEATHER_STATE_FRESH && has_hhmm) {
            lv_label_set_text_fmt(s_w_updated_lbl, "更新于 %s", hhmm);
        } else if (snap.status == WEATHER_STATE_OFFLINE_CACHED) {
            if (has_hhmm) {
                lv_label_set_text_fmt(s_w_updated_lbl, "离线缓存 · %s", hhmm);
            } else {
                lv_label_set_text(s_w_updated_lbl, "离线缓存");
            }
        } else if (has_hhmm) {
            lv_label_set_text_fmt(s_w_updated_lbl, "已过期 · %s", hhmm);
        } else {
            lv_label_set_text(s_w_updated_lbl, "已过期");
        }
    } else if (snap.status == WEATHER_STATE_NOT_CONFIGURED) {
        lv_label_set_text(s_w_updated_lbl, "待配置 ShowAPI Key");
    } else if (snap.status == WEATHER_STATE_OFFLINE_NO_DATA) {
        lv_label_set_text(s_w_updated_lbl, "等待联网更新");
    } else {
        lv_label_set_text(s_w_updated_lbl, "暂无天气数据");
    }
}

static void refresh_calendar(void)
{
    struct tm local_tm = {0};
    bool time_valid = (time_sync_get_local(&local_tm) == ESP_OK);

    if (s_c_clock_lbl != NULL) {
        if (time_valid) {
            app_settings_t cfg;
            settings_store_get(&cfg);
            int h12 = local_tm.tm_hour % 12;
            if (h12 == 0) {
                h12 = 12;
            }
            if (cfg.clock_24h) {
                lv_label_set_text_fmt(s_c_clock_lbl, "%02d:%02d", local_tm.tm_hour, local_tm.tm_min);
                if (s_c_ampm_lbl != NULL) {
                    lv_obj_set_hidden(s_c_ampm_lbl, true);
                }
            } else {
                lv_label_set_text_fmt(s_c_clock_lbl, "%d:%02d", h12, local_tm.tm_min);
                if (s_c_ampm_lbl != NULL) {
                    lv_label_set_text(s_c_ampm_lbl, local_tm.tm_hour < 12 ? "上午" : "下午");
                    lv_obj_set_hidden(s_c_ampm_lbl, false);
                }
            }
            if (s_c_date_lbl != NULL) {
                lv_label_set_text_fmt(s_c_date_lbl, "%04d年%d月%d日",
                                      local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday);
            }
        } else {
            lv_label_set_text(s_c_clock_lbl, "--:--");
            if (s_c_date_lbl != NULL) {
                lv_label_set_text(s_c_date_lbl, "----年--月--日");
            }
            if (s_c_ampm_lbl != NULL) {
                lv_obj_set_hidden(s_c_ampm_lbl, true);
            }
        }
    }

    bool day_changed = (time_valid != s_last_time_valid) ||
                       (time_valid &&
                        (local_tm.tm_year != s_last_year || local_tm.tm_yday != s_last_yday));

    if (day_changed) {
        bool rollover = s_last_time_valid && time_valid &&
                        (local_tm.tm_year != s_last_year || local_tm.tm_yday != s_last_yday);

        s_last_time_valid = time_valid;
        s_last_year = time_valid ? local_tm.tm_year : -1;
        s_last_yday = time_valid ? local_tm.tm_yday : -1;

        if (time_valid) {
            int year = local_tm.tm_year + 1900;
            int month = local_tm.tm_mon + 1;
            int day = local_tm.tm_mday;

            lv_label_set_text_fmt(s_c_year_lbl, "%d年", year);
            lv_label_set_text_fmt(s_c_month_lbl, "%d", month);
            lv_label_set_text_fmt(s_c_day_lbl, "%d", day);
            lv_obj_set_hidden(s_c_date_suffix_m, false);
            lv_obj_set_hidden(s_c_date_suffix_d, false);
            lv_label_set_text(s_c_week_lbl, calendar_weekday_zh(local_tm.tm_wday));

            char lunar_buf[32] = {0};
            if (calendar_format_lunar_zh(year, month, day, lunar_buf, sizeof(lunar_buf))) {
                lv_label_set_text(s_c_lunar_lbl, lunar_buf);
            } else {
                lv_label_set_text(s_c_lunar_lbl, "农历超出范围");
            }
        } else {
            lv_label_set_text(s_c_year_lbl, "今日日历");
            lv_label_set_text(s_c_month_lbl, "--");
            lv_label_set_text(s_c_day_lbl, "");
            lv_obj_set_hidden(s_c_date_suffix_m, true);
            lv_obj_set_hidden(s_c_date_suffix_d, true);
        }

        if (rollover) {
            (void)calendar_service_request_refresh();
        }
    }

    if (!time_valid) {
        time_sync_status_t ts = {0};
        time_sync_get_status(&ts);
        if (ts.state == TIME_SYNCING) {
            lv_label_set_text(s_c_week_lbl, "正在校时");
            lv_label_set_text(s_c_lunar_lbl, "正在同步网络时间");
        } else if (ts.state == TIME_SYNC_FAILED) {
            lv_label_set_text(s_c_week_lbl, "校时重试中");
            lv_label_set_text(s_c_lunar_lbl, "联网后自动同步");
        } else {
            lv_label_set_text(s_c_week_lbl, "等待校时");
            lv_label_set_text(s_c_lunar_lbl, "联网后自动同步");
        }
    }

    char today_key[16] = {0};
    bool has_key = time_valid && calendar_date_key_from_tm(&local_tm, today_key, sizeof(today_key));

    calendar_snapshot_t cal = {0};
    calendar_service_get_snapshot(&cal);

    if (has_key && cal.status == CALENDAR_ALMANAC_OK &&
        cal.has_data && strcmp(cal.data.date, today_key) == 0) {
        lv_label_set_text(s_c_yi_lbl, cal.data.yi);
        lv_label_set_text(s_c_ji_lbl, cal.data.ji);
        lv_obj_set_hidden(s_c_yi_row, false);
        lv_obj_set_hidden(s_c_ji_row, false);
        lv_obj_set_hidden(s_c_fallback_lbl, true);
    } else if (!time_valid || !api_client_is_configured()) {
        /* 无授权黄历源或时间未同步时，仅展示公历 + 星期 + 农历，不展示干扰性错误信息 */
        lv_obj_set_hidden(s_c_yi_row, true);
        lv_obj_set_hidden(s_c_ji_row, true);
        lv_obj_set_hidden(s_c_fallback_lbl, true);
    } else {
        lv_obj_set_hidden(s_c_yi_row, true);
        lv_obj_set_hidden(s_c_ji_row, true);
        lv_label_set_text(s_c_fallback_lbl,
                          (cal.status == CALENDAR_ALMANAC_LOADING) ? "宜忌同步中" : "宜忌暂未同步");
        lv_obj_set_hidden(s_c_fallback_lbl, false);
    }
}

static void refresh_all(void)
{
    refresh_weather();
    refresh_calendar();
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    refresh_all();
}

static void sync_mode_visibility(bool animate)
{
    lv_obj_t *show_card = (s_mode == WC_MODE_WEATHER) ? s_weather_card : s_cal_card;
    lv_obj_t *hide_card = (s_mode == WC_MODE_WEATHER) ? s_cal_card : s_weather_card;

    lv_anim_delete(show_card, anim_set_y_cb);
    lv_anim_delete(hide_card, anim_set_y_cb);

    lv_obj_set_hidden(hide_card, true);
    lv_obj_set_hidden(show_card, false);

    if (animate) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, show_card);
        lv_anim_set_exec_cb(&a, anim_set_y_cb);
        lv_anim_set_values(&a, 18, 8);
        lv_anim_set_duration(&a, WC_SWITCH_ANIM_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    } else {
        lv_obj_set_y(show_card, 8);
    }
}

static void build_weather_card(void)
{
    s_weather_card = lv_obj_create(s_view);
    make_static_nonclickable(s_weather_card);
    lv_obj_set_size(s_weather_card, WC_CARD_SIZE, WC_CARD_SIZE);
    lv_obj_set_pos(s_weather_card, 8, 8);
    lv_obj_set_style_bg_opa(s_weather_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(s_weather_card, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_weather_card, 44, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_weather_card, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_weather_card, 30, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_weather_card, 26, LV_PART_MAIN);

    /* 第一层：左上可点选 36px SemiBold 城市胶囊 + 右上 24px 轻量状态胶囊 */
    s_w_city_pill = lv_obj_create(s_weather_card);
    make_static_nonclickable(s_w_city_pill);
    lv_obj_set_size(s_w_city_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(s_w_city_pill, LV_ALIGN_TOP_LEFT, 0, -2);
    lv_obj_set_style_bg_color(s_w_city_pill, lv_color_hex(0x0B1620), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_w_city_pill, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_w_city_pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_w_city_pill, lv_color_hex(0x7DA2BD), LV_PART_MAIN);
    lv_obj_set_style_border_opa(s_w_city_pill, LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_radius(s_w_city_pill, 16, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_w_city_pill, 12, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_w_city_pill, 4, LV_PART_MAIN);

    s_w_city_lbl = lv_label_create(s_w_city_pill);
    lv_label_set_text(s_w_city_lbl, "广州 ▼");
    lv_obj_set_style_text_font(s_w_city_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    make_static_nonclickable(s_w_city_lbl);

    s_w_status_pill = lv_obj_create(s_weather_card);
    make_static_nonclickable(s_w_status_pill);
    lv_obj_set_size(s_w_status_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(s_w_status_pill, LV_ALIGN_TOP_RIGHT, 0, 2);
    lv_obj_set_style_bg_color(s_w_status_pill, lv_color_hex(0x1D2838), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_w_status_pill, LV_OPA_80, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_w_status_pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_w_status_pill, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
    lv_obj_set_style_radius(s_w_status_pill, 14, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_w_status_pill, 5, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_w_status_pill, 12, LV_PART_MAIN);

    s_w_status_lbl = lv_label_create(s_w_status_pill);
    lv_label_set_text(s_w_status_lbl, "缓存");
    lv_obj_set_style_text_font(s_w_status_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_status_lbl, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
    make_static_nonclickable(s_w_status_lbl);

    /* 第二层：中央视觉主焦点温度（96px SemiBold，微右 +8px 平衡右侧 ° 符号字重） */
    lv_obj_t *temp_row = lv_obj_create(s_weather_card);
    lv_obj_remove_style_all(temp_row);
    make_static_nonclickable(temp_row);
    lv_obj_set_size(temp_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(temp_row, LV_ALIGN_CENTER, 8, -56);
    lv_obj_set_flex_flow(temp_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(temp_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(temp_row, 4, LV_PART_MAIN);

    s_w_temp_lbl = lv_label_create(temp_row);
    lv_label_set_text(s_w_temp_lbl, "--");
    lv_obj_set_style_text_font(s_w_temp_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_temp_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    make_static_nonclickable(s_w_temp_lbl);

    s_w_deg_lbl = lv_label_create(temp_row);
    lv_label_set_text(s_w_deg_lbl, "°");
    lv_obj_set_style_text_font(s_w_deg_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_w_deg_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_w_deg_lbl, 6, LV_PART_MAIN);
    make_static_nonclickable(s_w_deg_lbl);

    /* 第三层：中央几何天气图标 + 36px 简短天气描述（整体随内容自适应居中） */
    lv_obj_t *cond_row = lv_obj_create(s_weather_card);
    lv_obj_remove_style_all(cond_row);
    make_static_nonclickable(cond_row);
    lv_obj_set_size(cond_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(cond_row, LV_ALIGN_CENTER, 0, 26);
    lv_obj_set_flex_flow(cond_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cond_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(cond_row, 14, LV_PART_MAIN);

    lv_obj_t *icon_box = lv_obj_create(cond_row);
    lv_obj_remove_style_all(icon_box);
    make_static_nonclickable(icon_box);
    lv_obj_set_size(icon_box, 58, 58);

    s_ico_sun = lv_obj_create(icon_box);
    lv_obj_remove_style_all(s_ico_sun);
    make_static_nonclickable(s_ico_sun);
    lv_obj_set_style_bg_color(s_ico_sun, lv_color_hex(0xFFD55A), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ico_sun, LV_OPA_COVER, LV_PART_MAIN);

    s_ico_moon = lv_obj_create(icon_box);
    lv_obj_remove_style_all(s_ico_moon);
    make_static_nonclickable(s_ico_moon);
    lv_obj_set_size(s_ico_moon, 32, 32);
    lv_obj_set_pos(s_ico_moon, 12, 12);
    lv_obj_set_style_radius(s_ico_moon, 16, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ico_moon, lv_color_hex(0xF5E2A8), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ico_moon, LV_OPA_COVER, LV_PART_MAIN);

    s_ico_moon_cut = lv_obj_create(icon_box);
    lv_obj_remove_style_all(s_ico_moon_cut);
    make_static_nonclickable(s_ico_moon_cut);
    lv_obj_set_size(s_ico_moon_cut, 26, 26);
    lv_obj_set_pos(s_ico_moon_cut, 21, 9);
    lv_obj_set_style_radius(s_ico_moon_cut, 13, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ico_moon_cut, LV_OPA_COVER, LV_PART_MAIN);

    s_ico_cloud_bump = lv_obj_create(icon_box);
    lv_obj_remove_style_all(s_ico_cloud_bump);
    make_static_nonclickable(s_ico_cloud_bump);
    lv_obj_set_size(s_ico_cloud_bump, 26, 24);
    lv_obj_set_pos(s_ico_cloud_bump, 14, 12);
    lv_obj_set_style_radius(s_ico_cloud_bump, 12, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ico_cloud_bump, LV_OPA_COVER, LV_PART_MAIN);

    s_ico_cloud_base = lv_obj_create(icon_box);
    lv_obj_remove_style_all(s_ico_cloud_base);
    make_static_nonclickable(s_ico_cloud_base);
    lv_obj_set_size(s_ico_cloud_base, 44, 18);
    lv_obj_set_pos(s_ico_cloud_base, 6, 20);
    lv_obj_set_style_radius(s_ico_cloud_base, 9, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ico_cloud_base, LV_OPA_COVER, LV_PART_MAIN);

    for (int i = 0; i < 3; i++) {
        s_ico_fx[i] = lv_obj_create(icon_box);
        lv_obj_remove_style_all(s_ico_fx[i]);
        make_static_nonclickable(s_ico_fx[i]);
        lv_obj_set_style_bg_opa(s_ico_fx[i], LV_OPA_COVER, LV_PART_MAIN);
    }

    s_w_cond_lbl = lv_label_create(cond_row);
    lv_label_set_text(s_w_cond_lbl, "同步中");
    lv_obj_set_style_text_font(s_w_cond_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    make_static_nonclickable(s_w_cond_lbl);

    /* 第四层：底部平衡双栏（左：湿度，右：原始数字 PM2.5）+ 紧凑更新时间 */
    lv_obj_t *metrics_row = lv_obj_create(s_weather_card);
    lv_obj_remove_style_all(metrics_row);
    make_static_nonclickable(metrics_row);
    lv_obj_set_size(metrics_row, 404, LV_SIZE_CONTENT);
    lv_obj_align(metrics_row, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_flex_flow(metrics_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(metrics_row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_w_hum_lbl = lv_label_create(metrics_row);
    lv_label_set_text(s_w_hum_lbl, "湿度 --");
    lv_obj_set_style_text_font(s_w_hum_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_width(s_w_hum_lbl, 192);
    lv_obj_set_style_text_align(s_w_hum_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    make_static_nonclickable(s_w_hum_lbl);

    lv_obj_t *sep = lv_obj_create(metrics_row);
    lv_obj_remove_style_all(sep);
    make_static_nonclickable(sep);
    lv_obj_set_size(sep, 1, 24);
    lv_obj_set_style_bg_color(sep, lv_color_hex(0x9CB8CE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sep, LV_OPA_40, LV_PART_MAIN);

    s_w_pm25_lbl = lv_label_create(metrics_row);
    lv_label_set_text(s_w_pm25_lbl, "PM2.5 --");
    lv_obj_set_style_text_font(s_w_pm25_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_width(s_w_pm25_lbl, 192);
    lv_obj_set_style_text_align(s_w_pm25_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    make_static_nonclickable(s_w_pm25_lbl);

    s_w_updated_lbl = lv_label_create(s_weather_card);
    lv_label_set_text(s_w_updated_lbl, "暂无天气数据");
    lv_obj_set_style_text_font(s_w_updated_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_width(s_w_updated_lbl, 404);
    lv_obj_set_style_text_align(s_w_updated_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_w_updated_lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
    make_static_nonclickable(s_w_updated_lbl);
}

static void populate_city_list(void);

static void sync_picker_tabs(void)
{
    bool is_prd = (s_picker_group == WEATHER_CITY_GROUP_PRD);
    lv_obj_set_style_bg_color(s_city_tab_prd, lv_color_hex(is_prd ? 0x26547C : 0x152330), LV_PART_MAIN);
    lv_obj_set_style_border_color(s_city_tab_prd, lv_color_hex(is_prd ? 0x62A8E5 : 0x2D4459), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_city_tab_major, lv_color_hex(!is_prd ? 0x26547C : 0x152330), LV_PART_MAIN);
    lv_obj_set_style_border_color(s_city_tab_major, lv_color_hex(!is_prd ? 0x62A8E5 : 0x2D4459), LV_PART_MAIN);
}

static void on_city_row_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    const char *city_id = (const char *)lv_event_get_user_data(e);
    if (city_id != NULL) {
        (void)weather_service_set_city(city_id);
        if (s_city_overlay != NULL) {
            lv_obj_set_hidden(s_city_overlay, true);
        }
        refresh_weather();
    }
}

static void populate_city_list(void)
{
    if (s_city_list == NULL) {
        return;
    }
    lv_obj_clean(s_city_list);

    size_t n = weather_city_count();
    for (size_t i = 0U; i < n; i++) {
        const weather_city_info_t *c = weather_city_at(i);
        if (c == NULL || c->group != s_picker_group) {
            continue;
        }
        bool selected = (strcmp(c->id, s_picker_selected_id) == 0);

        lv_obj_t *row = lv_btn_create(s_city_list);
        lv_obj_set_size(row, 376, 56);
        lv_obj_set_style_radius(row, 16, LV_PART_MAIN);
        lv_obj_set_style_bg_color(row, lv_color_hex(selected ? 0x1E4263 : 0x14222F), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(row, lv_color_hex(selected ? 0x62A8E5 : 0x243A4D), LV_PART_MAIN);
        lv_obj_set_style_pad_hor(row, 18, LV_PART_MAIN);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_add_event_cb(row, on_city_row_clicked, LV_EVENT_CLICKED, (void *)c->id);

        lv_obj_t *name_lbl = lv_label_create(row);
        lv_label_set_text(name_lbl, c->name_zh);
        lv_obj_set_style_text_font(name_lbl, ui_theme_font_body(), LV_PART_MAIN);
        lv_obj_set_style_text_color(name_lbl, lv_color_hex(0xFAF7F0), LV_PART_MAIN);
        make_static_nonclickable(name_lbl);

        lv_obj_t *reg_lbl = lv_label_create(row);
        lv_label_set_text_fmt(reg_lbl, selected ? "%s · 当前" : "%s", c->region_zh);
        lv_obj_set_style_text_font(reg_lbl, ui_theme_font_meta(), LV_PART_MAIN);
        lv_obj_set_style_text_color(reg_lbl, lv_color_hex(selected ? 0x8FD3FF : 0x9BB0C2), LV_PART_MAIN);
        make_static_nonclickable(reg_lbl);
    }

    lv_obj_scroll_to_y(s_city_list, 0, LV_ANIM_OFF);
}

static void on_picker_tab_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    weather_city_group_t grp = (weather_city_group_t)(intptr_t)lv_event_get_user_data(e);
    if (grp != s_picker_group) {
        s_picker_group = grp;
        sync_picker_tabs();
        populate_city_list();
    }
}

static void on_picker_close_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && s_city_overlay != NULL) {
        lv_obj_set_hidden(s_city_overlay, true);
    }
}

static lv_obj_t *create_picker_tab_btn(lv_obj_t *parent, const char *label, weather_city_group_t grp)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 196, 48);
    lv_obj_set_style_radius(btn, 16, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, on_picker_tab_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)grp);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, label);
    lv_obj_set_style_text_font(lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFAF7F0), LV_PART_MAIN);
    lv_obj_center(lbl);
    make_static_nonclickable(lbl);
    return btn;
}

static void build_city_picker_overlay(void)
{
    s_city_overlay = lv_obj_create(s_view);
    lv_obj_set_size(s_city_overlay, WC_CARD_SIZE, WC_CARD_SIZE);
    lv_obj_set_pos(s_city_overlay, 8, 8);
    lv_obj_set_scrollable(s_city_overlay, false);
    lv_obj_set_style_bg_color(s_city_overlay, lv_color_hex(0x101B24), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_city_overlay, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_city_overlay, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_city_overlay, lv_color_hex(0x365066), LV_PART_MAIN);
    lv_obj_set_style_radius(s_city_overlay, 44, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_city_overlay, 28, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_city_overlay, 24, LV_PART_MAIN);
    lv_obj_set_hidden(s_city_overlay, true);

    lv_obj_t *hdr = lv_obj_create(s_city_overlay);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, 408, 48);
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *title = lv_label_create(hdr);
    lv_label_set_text(title, "选择城市");
    lv_obj_set_style_text_font(title, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(title, lv_color_hex(0xFAF7F0), LV_PART_MAIN);
    make_static_nonclickable(title);

    lv_obj_t *back_btn = lv_btn_create(hdr);
    lv_obj_set_size(back_btn, 96, 44);
    lv_obj_set_style_radius(back_btn, 16, LV_PART_MAIN);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x1E3346), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(back_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(back_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(0x476B8A), LV_PART_MAIN);
    lv_obj_add_event_cb(back_btn, on_picker_close_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, "返回");
    lv_obj_set_style_text_font(back_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(back_lbl);
    make_static_nonclickable(back_lbl);

    lv_obj_t *tabs = lv_obj_create(s_city_overlay);
    lv_obj_remove_style_all(tabs);
    lv_obj_set_size(tabs, 408, 48);
    lv_obj_align(tabs, LV_ALIGN_TOP_MID, 0, 58);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tabs, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_city_tab_prd = create_picker_tab_btn(tabs, "珠三角九市", WEATHER_CITY_GROUP_PRD);
    s_city_tab_major = create_picker_tab_btn(tabs, "全国主要城市", WEATHER_CITY_GROUP_MAJOR);

    s_city_list = lv_obj_create(s_city_overlay);
    lv_obj_set_size(s_city_list, 408, 294);
    lv_obj_align(s_city_list, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_set_scroll_dir(s_city_list, LV_DIR_VER);
    lv_obj_set_style_bg_color(s_city_list, lv_color_hex(0x0B141B), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_city_list, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_city_list, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_city_list, lv_color_hex(0x223647), LV_PART_MAIN);
    lv_obj_set_style_radius(s_city_list, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_city_list, 14, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_city_list, 10, LV_PART_MAIN);
    lv_obj_set_flex_flow(s_city_list, LV_FLEX_FLOW_COLUMN);

    sync_picker_tabs();
    populate_city_list();
}

static void open_city_picker_overlay(void)
{
    if (s_city_overlay == NULL) {
        return;
    }
    weather_snapshot_t snap;
    weather_service_get_snapshot(&snap);
    snprintf(s_picker_selected_id, sizeof(s_picker_selected_id), "%s", snap.selected_city_id);

    const weather_city_info_t *cur = weather_city_find_by_id(snap.selected_city_id);
    if (cur != NULL) {
        s_picker_group = cur->group;
    }
    sync_picker_tabs();
    populate_city_list();
    lv_obj_set_hidden(s_city_overlay, false);
}

static void build_almanac_row(lv_obj_t *parent_card,
                              int align_y,
                              const char *tag_txt,
                              uint32_t pill_bg,
                              uint32_t pill_border,
                              uint32_t pill_fg,
                              uint32_t body_fg,
                              lv_obj_t **out_row,
                              lv_obj_t **out_lbl)
{
    lv_obj_t *row = lv_obj_create(parent_card);
    lv_obj_remove_style_all(row);
    make_static_nonclickable(row);
    lv_obj_set_size(row, 404, LV_SIZE_CONTENT);
    lv_obj_align(row, LV_ALIGN_BOTTOM_LEFT, 0, align_y);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 12, LV_PART_MAIN);

    lv_obj_t *pill = lv_obj_create(row);
    make_static_nonclickable(pill);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(pill, lv_color_hex(pill_bg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(pill, lv_color_hex(pill_border), LV_PART_MAIN);
    lv_obj_set_style_radius(pill, 12, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(pill, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(pill, 10, LV_PART_MAIN);

    lv_obj_t *pill_lbl = lv_label_create(pill);
    lv_label_set_text(pill_lbl, tag_txt);
    lv_obj_set_style_text_font(pill_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(pill_lbl, lv_color_hex(pill_fg), LV_PART_MAIN);
    make_static_nonclickable(pill_lbl);

    lv_obj_t *txt = lv_label_create(row);
    lv_label_set_text(txt, "");
    lv_obj_set_style_text_font(txt, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(txt, lv_color_hex(body_fg), LV_PART_MAIN);
    lv_obj_set_width(txt, 336);
    lv_label_set_long_mode(txt, LV_LABEL_LONG_DOT);
    make_static_nonclickable(txt);

    *out_row = row;
    *out_lbl = txt;
}

static void build_calendar_card(void)
{
    s_cal_card = lv_obj_create(s_view);
    make_static_nonclickable(s_cal_card);
    lv_obj_set_size(s_cal_card, WC_CARD_SIZE, WC_CARD_SIZE);
    lv_obj_set_pos(s_cal_card, 8, 8);
    lv_obj_set_style_bg_color(s_cal_card, lv_color_hex(0x101E25), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(s_cal_card, lv_color_hex(0x152B34), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(s_cal_card, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_cal_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_cal_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_cal_card, lv_color_hex(0x4E4532), LV_PART_MAIN);
    lv_obj_set_style_radius(s_cal_card, 44, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_cal_card, 30, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_cal_card, 24, LV_PART_MAIN);
    lv_obj_set_hidden(s_cal_card, true);

    s_c_year_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_year_lbl, "今日日历");
    lv_obj_set_style_text_font(s_c_year_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_year_lbl, lv_color_hex(0x9FB3BC), LV_PART_MAIN);
    lv_obj_align(s_c_year_lbl, LV_ALIGN_TOP_LEFT, 0, 0);
    make_static_nonclickable(s_c_year_lbl);
    lv_obj_set_hidden(s_c_year_lbl, true);

    /* 第一视觉中心：96px 时间 */
    s_c_clock_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_clock_lbl, "--:--");
    lv_obj_set_style_text_font(s_c_clock_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_clock_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(s_c_clock_lbl, 2, LV_PART_MAIN);
    lv_obj_align(s_c_clock_lbl, LV_ALIGN_TOP_MID, 0, 34);
    make_static_nonclickable(s_c_clock_lbl);

    s_c_ampm_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_ampm_lbl, "");
    lv_obj_set_style_text_font(s_c_ampm_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_ampm_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_align(s_c_ampm_lbl, LV_ALIGN_TOP_MID, 132, 52);
    make_static_nonclickable(s_c_ampm_lbl);
    lv_obj_set_hidden(s_c_ampm_lbl, true);

    /* 第二层级：公历日期 */
    s_c_date_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_date_lbl, "----年--月--日");
    lv_obj_set_style_text_font(s_c_date_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_date_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_align(s_c_date_lbl, LV_ALIGN_TOP_MID, 0, 168);
    make_static_nonclickable(s_c_date_lbl);

    lv_obj_t *accent = lv_obj_create(s_cal_card);
    lv_obj_remove_style_all(accent);
    lv_obj_set_size(accent, 96, 2);
    lv_obj_set_style_bg_color(accent, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(accent, LV_OPA_60, LV_PART_MAIN);
    lv_obj_align(accent, LV_ALIGN_TOP_MID, 0, 220);
    make_static_nonclickable(accent);

    /* 公历主日期（96px SemiBold 数字 + 36px SemiBold 月日） */
    lv_obj_t *date_row = lv_obj_create(s_cal_card);
    s_c_date_row = date_row;
    lv_obj_remove_style_all(date_row);
    make_static_nonclickable(date_row);
    lv_obj_set_size(date_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(date_row, LV_ALIGN_TOP_LEFT, 0, 38);
    lv_obj_set_flex_flow(date_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(date_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(date_row, 4, LV_PART_MAIN);

    s_c_month_lbl = lv_label_create(date_row);
    lv_label_set_text(s_c_month_lbl, "--");
    lv_obj_set_style_text_font(s_c_month_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_month_lbl, lv_color_hex(0xFAF6EE), LV_PART_MAIN);
    make_static_nonclickable(s_c_month_lbl);

    s_c_date_suffix_m = lv_label_create(date_row);
    lv_label_set_text(s_c_date_suffix_m, "月");
    lv_obj_set_style_text_font(s_c_date_suffix_m, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_date_suffix_m, lv_color_hex(0xFAF6EE), LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_c_date_suffix_m, 10, LV_PART_MAIN);
    make_static_nonclickable(s_c_date_suffix_m);

    s_c_day_lbl = lv_label_create(date_row);
    lv_label_set_text(s_c_day_lbl, "");
    lv_obj_set_style_text_font(s_c_day_lbl, ui_theme_font_num_lg(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_day_lbl, lv_color_hex(0xFAF6EE), LV_PART_MAIN);
    make_static_nonclickable(s_c_day_lbl);

    s_c_date_suffix_d = lv_label_create(date_row);
    lv_label_set_text(s_c_date_suffix_d, "日");
    lv_obj_set_style_text_font(s_c_date_suffix_d, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_date_suffix_d, lv_color_hex(0xFAF6EE), LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(s_c_date_suffix_d, 10, LV_PART_MAIN);
    make_static_nonclickable(s_c_date_suffix_d);

    /* 星期（36px SemiBold 香槟金） */
    s_c_week_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_week_lbl, "等待校时");
    lv_obj_set_style_text_font(s_c_week_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_week_lbl, lv_color_hex(0xE2C68D), LV_PART_MAIN);
    lv_obj_align(s_c_week_lbl, LV_ALIGN_TOP_MID, 0, 236);
    lv_obj_set_style_text_font(s_c_week_lbl, ui_theme_font_body(), LV_PART_MAIN);
    make_static_nonclickable(s_c_week_lbl);

    /* 农历日期（30px Medium 象牙灰） */
    s_c_lunar_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_lunar_lbl, "联网后自动同步");
    lv_obj_set_style_text_font(s_c_lunar_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_lunar_lbl, lv_color_hex(0xD8D2C5), LV_PART_MAIN);
    lv_obj_set_width(s_c_lunar_lbl, 404);
    lv_label_set_long_mode(s_c_lunar_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_c_lunar_lbl, LV_ALIGN_TOP_MID, 0, 286);
    lv_obj_set_style_text_font(s_c_lunar_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    make_static_nonclickable(s_c_lunar_lbl);

    /* 细分隔线 */
    lv_obj_t *divider = lv_obj_create(s_cal_card);
    lv_obj_remove_style_all(divider);
    make_static_nonclickable(divider);
    lv_obj_set_size(divider, 404, 1);
    lv_obj_align(divider, LV_ALIGN_BOTTOM_LEFT, 0, -134);
    lv_obj_set_style_bg_color(divider, lv_color_hex(0x273E47), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, LV_PART_MAIN);

    build_almanac_row(s_cal_card, -74, "宜", 0x18352E, 0x3A6E5C, 0x8AD4B5, 0xE7EFEA,
                      &s_c_yi_row, &s_c_yi_lbl);
    build_almanac_row(s_cal_card, -16, "忌", 0x3A2122, 0x763C39, 0xE0877B, 0xEFE5E3,
                      &s_c_ji_row, &s_c_ji_lbl);

    lv_obj_set_hidden(s_c_date_row, true);

    s_c_fallback_lbl = lv_label_create(s_cal_card);
    lv_label_set_text(s_c_fallback_lbl, "宜忌暂未同步");
    lv_obj_set_style_text_font(s_c_fallback_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_c_fallback_lbl, lv_color_hex(0x8A9BA3), LV_PART_MAIN);
    lv_obj_align(s_c_fallback_lbl, LV_ALIGN_BOTTOM_LEFT, 0, -48);
    make_static_nonclickable(s_c_fallback_lbl);
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

void ui_weather_calendar_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    s_view = lv_obj_create(parent);
    make_static_nonclickable(s_view);
    lv_obj_set_size(s_view, WC_VIEW_SIZE, WC_VIEW_SIZE);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);

    build_weather_card();
    build_calendar_card();
    build_city_picker_overlay();
    sync_mode_visibility(false);
    refresh_all();

    s_timer = lv_timer_create(timer_cb, WC_REFRESH_MS, NULL);
    lv_timer_pause(s_timer);

    ESP_LOGI(TAG, "Weather & Calendar 双模式全屏视图已创建（默认 Weather，单击切换）");
}

void ui_weather_calendar_set_active(bool active)
{
    if (s_view == NULL || s_timer == NULL) {
        return;
    }

    if (active) {
        /* 规格要求：打开天气页仅刷新界面快照，绝不主动发起请求 */
        refresh_all();
        lv_timer_resume(s_timer);
    } else {
        if (s_city_overlay != NULL) {
            lv_obj_set_hidden(s_city_overlay, true);
        }
        lv_timer_pause(s_timer);
    }
}

void ui_weather_calendar_on_tap(int32_t x, int32_t y)
{
    if (s_view == NULL) {
        return;
    }
    if (ui_weather_calendar_is_overlay_open()) {
        return;
    }

    if (s_mode == WC_MODE_WEATHER && x < 260 && y < 106) {
        open_city_picker_overlay();
        return;
    }

    s_mode = (s_mode == WC_MODE_WEATHER) ? WC_MODE_CALENDAR : WC_MODE_WEATHER;
    sync_mode_visibility(true);
    refresh_all();
    ESP_LOGD(TAG, "单击切换显示模式 -> %s",
             (s_mode == WC_MODE_WEATHER) ? "Weather" : "Calendar");
}

bool ui_weather_calendar_is_overlay_open(void)
{
    return (s_city_overlay != NULL) && !lv_obj_is_hidden(s_city_overlay);
}
