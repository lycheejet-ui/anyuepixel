#include "ui_hw_baseline.h"
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "board_audio.h"
#include "board_imu.h"
#include "board_rtc.h"
#include "power_manager.h"
#include "ui_settings.h"
#include "ui_shell.h"

static const char *TAG = "ui_hw_baseline";

#define TOUCH_DEBOUNCE_US       (250 * 1000LL)
#define BASELINE_REFRESH_MS     500U

static lv_obj_t *s_diag = NULL;
static lv_obj_t *s_pmu_line1_lbl = NULL;
static lv_obj_t *s_pmu_line2_lbl = NULL;
static lv_obj_t *s_rtc_lbl = NULL;
static lv_obj_t *s_imu_acc_lbl = NULL;
static lv_obj_t *s_imu_gyro_lbl = NULL;
static lv_obj_t *s_audio_status_lbl = NULL;
static bool s_last_display_off = false;

static uint32_t s_tap_count = 0;
static int64_t s_last_tap_us = 0;
static uint16_t s_last_mic_rms = 0;
static bool s_has_mic_rms = false;

static lv_obj_t *create_dash_card(lv_obj_t *parent, lv_coord_t y, lv_coord_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_size(card, 448, h);
    lv_obj_set_pos(card, 16, y);
    lv_obj_set_style_radius(card, 12, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 12, LV_PART_MAIN);
    return card;
}

static lv_obj_t *create_action_btn(lv_obj_t *parent, const char *text, lv_color_t bg_hex,
                                   lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h,
                                   lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_radius(btn, 12, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, bg_hex, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

static void update_audio_status_label(void)
{
    if (s_audio_status_lbl == NULL) {
        return;
    }
    if (s_has_mic_rms) {
        lv_label_set_text_fmt(s_audio_status_lbl, "Mic RMS: %u  |  Tap: %" PRIu32 " (RAM)",
                              (unsigned)s_last_mic_rms, s_tap_count);
    } else {
        lv_label_set_text_fmt(s_audio_status_lbl, "Mic RMS: --  |  Tap: %" PRIu32 " (RAM)",
                              s_tap_count);
    }
}

static void on_set_rtc_demo_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    struct tm demo_tm = {
        .tm_sec = 0,
        .tm_min = 0,
        .tm_hour = 14,
        .tm_mday = 29,
        .tm_mon = 10,     // 11 月 (0-based)
        .tm_year = 126,   // 2026 年 (since 1900)
        .tm_wday = 0,
    };
    esp_err_t ret = board_rtc_set_time(&demo_tm);
    ESP_LOGI(TAG, "写入 RTC 基准时间: %s", esp_err_to_name(ret));
}

static void on_beep_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    power_manager_set_timeout_inhibited(true);
    board_audio_play_test_tone();
    power_manager_set_timeout_inhibited(false);
}

static void on_mic_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    power_manager_set_timeout_inhibited(true);
    uint16_t rms = 0;
    if (board_audio_sample_mic_rms(&rms) == ESP_OK) {
        s_last_mic_rms = rms;
        s_has_mic_rms = true;
        update_audio_status_label();
    }
    power_manager_set_timeout_inhibited(false);
}

static void on_tap_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    int64_t now_us = esp_timer_get_time();
    if (s_last_tap_us != 0 && (now_us - s_last_tap_us) < TOUCH_DEBOUNCE_US) {
        return;
    }
    s_last_tap_us = now_us;
    s_tap_count++;
    update_audio_status_label();
    ESP_LOGI(TAG, "触摸测试计数: %" PRIu32, s_tap_count);
}

static void refresh_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    // 同步 LVGL 触摸活跃时间到共享电源管理器
    if (lv_display_get_inactive_time(NULL) < 600U) {
        power_manager_notify_activity();
    }

    // 1. 刷新 PMU 与诊断面板电量状态
    power_snapshot_t snap;
    power_manager_get_snapshot(&snap);

    if (s_pmu_line1_lbl != NULL && s_pmu_line2_lbl != NULL) {
        if (!snap.pmu.ready) {
            lv_label_set_text(s_pmu_line1_lbl, "PMU: Not Ready");
            lv_label_set_text(s_pmu_line2_lbl, "Runtime: Estimating...");
        } else {
            lv_label_set_text_fmt(s_pmu_line1_lbl, "SOC:%d%%  VBAT:%umV  VBUS:%umV  %s",
                                  snap.pmu.soc_percent, (unsigned)snap.pmu.batt_mv,
                                  (unsigned)snap.pmu.vbus_mv, snap.pmu.charging ? "CHG" : "DISC");
            if (snap.runtime_state == POWER_RUNTIME_CHARGING) {
                lv_label_set_text(s_pmu_line2_lbl, "Runtime: Charging");
            } else if (snap.runtime_state == POWER_RUNTIME_VALID) {
                lv_label_set_text_fmt(s_pmu_line2_lbl, "Runtime: ~%" PRIu32 "h %" PRIu32 "m (est)",
                                      snap.est_minutes / 60U, snap.est_minutes % 60U);
            } else {
                lv_label_set_text(s_pmu_line2_lbl, "Runtime: Estimating...");
            }
        }
    }

    // 2. 诊断界面仅在开启时轮询 PCF85063 RTC 与 QMI8658 IMU，避免空闲状态额外占总线
    if (s_diag != NULL && !lv_obj_is_hidden(s_diag)) {
        struct tm tm_now = {0};
        bool rtc_ok = false;
        if (board_rtc_get_time(&tm_now, &rtc_ok) == ESP_OK) {
            if (s_rtc_lbl != NULL) {
                lv_label_set_text_fmt(s_rtc_lbl, "%04d-%02d-%02d %02d:%02d:%02d (%s)",
                                      tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                                      tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec,
                                      rtc_ok ? "OK" : "UNSET");
            }
        } else if (s_rtc_lbl != NULL) {
            lv_label_set_text(s_rtc_lbl, "RTC: Read Error");
        }

        board_imu_sample_t imu = {0};
        if (board_imu_read(&imu) == ESP_OK && s_imu_acc_lbl != NULL && s_imu_gyro_lbl != NULL) {
            lv_label_set_text_fmt(s_imu_acc_lbl, "ACC (m/s2): X=%+.2f  Y=%+.2f  Z=%+.2f",
                                  (double)imu.accel_x, (double)imu.accel_y, (double)imu.accel_z);
            lv_label_set_text_fmt(s_imu_gyro_lbl, "GYR (dps):  X=%+.1f  Y=%+.1f  Z=%+.1f",
                                  (double)imu.gyro_x, (double)imu.gyro_y, (double)imu.gyro_z);
        }
    }

    // 4. 同步 DISPLAY_OFF 挂起/恢复与 Settings 实时电量
    bool display_off = (snap.state == POWER_STATE_DISPLAY_OFF);
    if (display_off != s_last_display_off) {
        s_last_display_off = display_off;
        ui_shell_set_display_suspended(display_off);
    }

    if (ui_settings_is_open()) {
        ui_settings_refresh(&snap);
    }
}

static void on_diag_back_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        ui_hw_baseline_hide_diagnostics();
    }
}

void ui_hw_baseline_create(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B162C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);

    // 主视图：全屏四模块系统 Shell（笑虾虾 → 天气日历 → 股票行情 → 笑虾虾语音）
    ui_shell_init(scr);

    // 诊断面板：默认隐藏，承载原有硬件基线读数，可从设置面板进入
    s_diag = lv_obj_create(scr);
    lv_obj_set_scrollable(s_diag, false);
    lv_obj_set_size(s_diag, 480, 480);
    lv_obj_set_pos(s_diag, 0, 0);
    lv_obj_set_style_bg_color(s_diag, lv_color_hex(0x0B162C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_diag, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_diag, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_diag, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_diag, 0, LV_PART_MAIN);
    lv_obj_set_hidden(s_diag, true);

    lv_obj_t *diag_header = lv_obj_create(s_diag);
    lv_obj_set_scrollable(diag_header, false);
    lv_obj_set_size(diag_header, 480, 48);
    lv_obj_set_pos(diag_header, 0, 0);
    lv_obj_set_style_bg_color(diag_header, lv_color_hex(0x111F3D), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(diag_header, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(diag_header, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(diag_header, 0, LV_PART_MAIN);

    lv_obj_t *diag_back = lv_button_create(diag_header);
    lv_obj_set_size(diag_back, 92, 34);
    lv_obj_align(diag_back, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_set_style_bg_color(diag_back, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_radius(diag_back, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(diag_back, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(diag_back, on_diag_back_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *diag_back_lbl = lv_label_create(diag_back);
    lv_label_set_text(diag_back_lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(diag_back_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_back_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_center(diag_back_lbl);

    lv_obj_t *diag_title = lv_label_create(diag_header);
    lv_label_set_text(diag_title, "HARDWARE DIAGNOSTICS");
    lv_obj_set_style_text_font(diag_title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(diag_title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(diag_title, LV_ALIGN_CENTER, 24, 0);

    // Card 1: AXP2101 PMU
    lv_obj_t *pmu_card = create_dash_card(s_diag, 56, 78);
    lv_obj_t *pmu_title = lv_label_create(pmu_card);
    lv_label_set_text(pmu_title, "PMU AXP2101 (E-Gauge)");
    lv_obj_set_style_text_font(pmu_title, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(pmu_title, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_set_pos(pmu_title, 0, -2);

    s_pmu_line1_lbl = lv_label_create(pmu_card);
    lv_label_set_text(s_pmu_line1_lbl, "SOC:--%  VBAT:--mV");
    lv_obj_set_style_text_font(s_pmu_line1_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_pmu_line1_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_set_pos(s_pmu_line1_lbl, 0, 16);

    s_pmu_line2_lbl = lv_label_create(pmu_card);
    lv_label_set_text(s_pmu_line2_lbl, "Runtime: Estimating...");
    lv_obj_set_style_text_font(s_pmu_line2_lbl, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_pmu_line2_lbl, lv_color_hex(0x94A3B8), LV_PART_MAIN);
    lv_obj_set_pos(s_pmu_line2_lbl, 0, 40);

    // Card 2: PCF85063 RTC
    lv_obj_t *rtc_card = create_dash_card(s_diag, 142, 76);
    lv_obj_t *rtc_title = lv_label_create(rtc_card);
    lv_label_set_text(rtc_title, "RTC PCF85063ATL (0x51)");
    lv_obj_set_style_text_font(rtc_title, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(rtc_title, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_set_pos(rtc_title, 0, -2);

    s_rtc_lbl = lv_label_create(rtc_card);
    lv_label_set_text(s_rtc_lbl, "2000-00-00 00:00:00 (UNSET)");
    lv_obj_set_style_text_font(s_rtc_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_rtc_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_set_pos(s_rtc_lbl, 0, 22);

    create_action_btn(rtc_card, "Set Demo", lv_color_hex(0x1E3A5F),
                      320, 4, 102, 44, on_set_rtc_demo_clicked);

    // Card 3: QMI8658 IMU
    lv_obj_t *imu_card = create_dash_card(s_diag, 226, 78);
    lv_obj_t *imu_title = lv_label_create(imu_card);
    lv_label_set_text(imu_title, "IMU QMI8658 (0x6B)");
    lv_obj_set_style_text_font(imu_title, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(imu_title, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_set_pos(imu_title, 0, -2);

    s_imu_acc_lbl = lv_label_create(imu_card);
    lv_label_set_text(s_imu_acc_lbl, "ACC (m/s2): --");
    lv_obj_set_style_text_font(s_imu_acc_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_imu_acc_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_set_pos(s_imu_acc_lbl, 0, 16);

    s_imu_gyro_lbl = lv_label_create(imu_card);
    lv_label_set_text(s_imu_gyro_lbl, "GYR (dps):  --");
    lv_obj_set_style_text_font(s_imu_gyro_lbl, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_imu_gyro_lbl, lv_color_hex(0x94A3B8), LV_PART_MAIN);
    lv_obj_set_pos(s_imu_gyro_lbl, 0, 40);

    // Card 4: Audio (ES8311 / ES7210) & Touch Counter
    lv_obj_t *io_card = create_dash_card(s_diag, 312, 152);
    lv_obj_t *io_title = lv_label_create(io_card);
    lv_label_set_text(io_title, "AUDIO (ES8311/ES7210) & TOUCH BASELINE");
    lv_obj_set_style_text_font(io_title, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(io_title, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_set_pos(io_title, 0, -2);

    s_audio_status_lbl = lv_label_create(io_card);
    lv_obj_set_style_text_font(s_audio_status_lbl, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(s_audio_status_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_set_pos(s_audio_status_lbl, 0, 22);
    update_audio_status_label();

    create_action_btn(io_card, LV_SYMBOL_AUDIO " BEEP", lv_color_hex(0xD92B2B),
                      0, 58, 132, 64, on_beep_clicked);
    create_action_btn(io_card, LV_SYMBOL_VOLUME_MAX " MIC", lv_color_hex(0x0E7490),
                      145, 58, 132, 64, on_mic_clicked);
    create_action_btn(io_card, "TAP +1", lv_color_hex(0xD92B2B),
                      290, 58, 132, 64, on_tap_clicked);

    // 初始化全屏系统设置面板（默认隐藏，位于最顶层）
    ui_settings_init(scr);

    lv_timer_t *t = lv_timer_create(refresh_timer_cb, BASELINE_REFRESH_MS, NULL);
    refresh_timer_cb(t);
}

void ui_hw_baseline_show_diagnostics(void)
{
    if (s_diag == NULL) {
        return;
    }
    lv_obj_set_hidden(s_diag, false);
    lv_obj_move_foreground(s_diag);
    ESP_LOGI(TAG, "打开硬件诊断面板");
}

void ui_hw_baseline_hide_diagnostics(void)
{
    if (s_diag == NULL) {
        return;
    }
    lv_obj_set_hidden(s_diag, true);
    ESP_LOGI(TAG, "关闭硬件诊断面板");
}

bool ui_hw_baseline_is_diagnostics_open(void)
{
    return (s_diag != NULL) && !lv_obj_is_hidden(s_diag);
}
