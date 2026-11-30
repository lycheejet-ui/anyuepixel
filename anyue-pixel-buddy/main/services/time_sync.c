/*
 * SNTP 时间同步
 *
 * - 同步成功后把本地时间写入 PCF85063 硬件 RTC，断网期间仍可走时。
 * - RTC 写入放在一次性定时器中执行，避免在 lwIP/SNTP 回调线程里做 I2C 事务。
 * - 时区使用 POSIX TZ 字符串（默认 "CST-8" 即 Asia/Shanghai）。
 */

#include "time_sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "board_rtc.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "time_sync";

#define TIME_SYNC_DEFAULT_SERVER "pool.ntp.org"
#define TIME_SYNC_DEFAULT_TZ     "CST-8"

static SemaphoreHandle_t s_lock;
static esp_timer_handle_t s_rtc_timer;
static bool s_inited;
static time_sync_status_t s_status = {
    .state = TIME_SYNC_STATE_IDLE,
    .last_sync_unix = 0,
};

static void lock(void)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

static void apply_timezone(const char *tz)
{
    if (tz == NULL || tz[0] == '\0') {
        tz = TIME_SYNC_DEFAULT_TZ;
    }
    setenv("TZ", tz, 1);
    tzset();

    lock();
    snprintf(s_status.tz, sizeof(s_status.tz), "%s", tz);
    unlock();
}

bool time_sync_validate_rtc_tm(const struct tm *tm_val, bool integrity_ok, time_t *out_epoch)
{
    if (tm_val == NULL || !integrity_ok) {
        return false;
    }

    if (tm_val->tm_year < 120 || tm_val->tm_year > 199 ||
        tm_val->tm_mon < 0 || tm_val->tm_mon > 11 ||
        tm_val->tm_mday < 1 || tm_val->tm_mday > 31 ||
        tm_val->tm_hour < 0 || tm_val->tm_hour > 23 ||
        tm_val->tm_min < 0 || tm_val->tm_min > 59 ||
        tm_val->tm_sec < 0 || tm_val->tm_sec > 59) {
        return false;
    }

    struct tm copy = *tm_val;
    copy.tm_isdst = -1;
    time_t epoch = mktime(&copy);
    if (epoch == (time_t)-1 || (int64_t)epoch < TIME_SYNC_VALID_EPOCH) {
        return false;
    }

    /* 拒绝 2 月 31 日等经 mktime 归一化跨月的非法日期 */
    if (copy.tm_year != tm_val->tm_year ||
        copy.tm_mon != tm_val->tm_mon ||
        copy.tm_mday != tm_val->tm_mday ||
        copy.tm_hour != tm_val->tm_hour ||
        copy.tm_min != tm_val->tm_min ||
        copy.tm_sec != tm_val->tm_sec) {
        return false;
    }

    if (out_epoch != NULL) {
        *out_epoch = epoch;
    }
    return true;
}

static void restore_from_rtc(void)
{
    if (!board_rtc_is_ready()) {
        ESP_LOGW(TAG, "硬件 RTC 未就绪，等待 SNTP 校时");
        return;
    }

    struct tm rtc_tm = {0};
    bool integrity_ok = false;
    esp_err_t err = board_rtc_get_time(&rtc_tm, &integrity_ok);
    time_t epoch = 0;

    if (err != ESP_OK || !time_sync_validate_rtc_tm(&rtc_tm, integrity_ok, &epoch)) {
        ESP_LOGW(TAG, "硬件 RTC 时间无效或未校准（err=%s, integrity=%d），等待 SNTP 校时",
                 esp_err_to_name(err), integrity_ok ? 1 : 0);
        return;
    }

    struct timeval tv = {
        .tv_sec = epoch,
        .tv_usec = 0,
    };
    if (settimeofday(&tv, NULL) == 0) {
        lock();
        s_status.rtc_restored = true;
        unlock();
        ESP_LOGI(TAG, "已从硬件 RTC 恢复系统时间：%04d-%02d-%02d %02d:%02d:%02d",
                 rtc_tm.tm_year + 1900, rtc_tm.tm_mon + 1, rtc_tm.tm_mday,
                 rtc_tm.tm_hour, rtc_tm.tm_min, rtc_tm.tm_sec);
    } else {
        ESP_LOGW(TAG, "settimeofday 恢复 RTC 时间失败");
    }
}

/* 在独立定时器上下文中写 RTC，避免占用 lwIP 线程做 I2C 事务 */
static void rtc_write_timer_cb(void *arg)
{
    (void)arg;
    if (!board_rtc_is_ready()) {
        return;
    }

    struct tm local = {0};
    time_t now = time(NULL);
    localtime_r(&now, &local);

    esp_err_t err = board_rtc_set_time(&local);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "硬件 RTC 已同步：%04d-%02d-%02d %02d:%02d:%02d",
                 local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 local.tm_hour, local.tm_min, local.tm_sec);
    } else {
        ESP_LOGW(TAG, "写入硬件 RTC 失败: %s", esp_err_to_name(err));
    }
}

static void on_time_synced(struct timeval *tv)
{
    time_t now = (tv != NULL) ? tv->tv_sec : time(NULL);

    lock();
    s_status.state = TIME_SYNC_STATE_SYNCED;
    s_status.last_sync_unix = (int64_t)now;
    unlock();

    ESP_LOGI(TAG, "SNTP 同步完成（Unix=%lld）", (long long)now);

    if (s_rtc_timer != NULL) {
        (void)esp_timer_stop(s_rtc_timer);
        (void)esp_timer_start_once(s_rtc_timer, 10ULL * 1000ULL);
    }
}

esp_err_t time_sync_init(const char *server, const char *tz)
{
    if (s_inited) {
        return ESP_OK;
    }

    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    const esp_timer_create_args_t timer_args = {
        .callback = rtc_write_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "rtc_sync",
        .skip_unhandled_events = true,
    };
    esp_err_t err = esp_timer_create(&timer_args, &s_rtc_timer);
    if (err != ESP_OK) {
        return err;
    }

    apply_timezone(tz);
    restore_from_rtc();

    const char *ntp_server = (server != NULL && server[0] != '\0') ? server : TIME_SYNC_DEFAULT_SERVER;

    lock();
    snprintf(s_status.server, sizeof(s_status.server), "%s", ntp_server);
    s_status.state = TIME_SYNC_STATE_WAITING_NET;
    unlock();

    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, ntp_server);
    esp_sntp_set_time_sync_notification_cb(on_time_synced);
    esp_sntp_init();

    s_inited = true;
    ESP_LOGI(TAG, "SNTP 已启动：server=%s, TZ=%s", ntp_server, s_status.tz);
    return ESP_OK;
}

esp_err_t time_sync_set_timezone(const char *tz)
{
    if (tz == NULL || tz[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    apply_timezone(tz);
    ESP_LOGI(TAG, "时区已更新：%s", tz);
    return ESP_OK;
}

void time_sync_request(void)
{
    if (!s_inited) {
        return;
    }
    ESP_LOGI(TAG, "请求立即重新同步时间");
    esp_sntp_restart();
}

void time_sync_get_status(time_sync_status_t *out)
{
    if (out == NULL) {
        return;
    }
    lock();
    *out = s_status;
    unlock();
}

const char *time_sync_state_name(time_sync_state_t state)
{
    switch (state) {
    case TIME_SYNC_STATE_IDLE:        return "未启动";
    case TIME_SYNC_STATE_WAITING_NET: return "等待网络";
    case TIME_SYNC_STATE_SYNCED:      return "已同步";
    case TIME_SYNC_STATE_FAILED:      return "同步失败";
    default:                          return "未知";
    }
}

bool time_sync_is_valid(void)
{
    return (int64_t)time(NULL) >= TIME_SYNC_VALID_EPOCH;
}

esp_err_t time_sync_get_local(struct tm *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    time_t now = time(NULL);
    localtime_r(&now, out);

    return ((int64_t)now >= TIME_SYNC_VALID_EPOCH) ? ESP_OK : ESP_ERR_INVALID_STATE;
}
