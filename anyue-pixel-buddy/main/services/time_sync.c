/*
 * 自动时间同步与 PCF85063 双向同步服务（ESP-IDF 6.0.2 ESP-NETIF SNTP）
 *
 * - 启动阶段读取 PCF85063：若有效则立即恢复系统时间（TIME_RESTORED_FROM_RTC），
 *   若掉电/无效则进入 TIME_INVALID 等待网络校时。
 * - 使用 esp_netif_sntp_init() 仅初始化一次多路 NTP 服务器（优先 ntp.tencent.com）。
 * - Wi-Fi GOT_IP 后唤醒后台 task 触发 esp_netif_sntp_start() + 15s 等待 + 退避重试。
 * - 校时成功通过 NETIF_SNTP_TIME_SYNC 仅在必要时回写 RTC，并通知日历服务刷新。
 */

#include "time_sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "board_rtc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "time_sync";

#define TIME_SYNC_DEFAULT_SERVER    "ntp.tencent.com"
#define TIME_SYNC_DEFAULT_TZ        "CST-8"
#define TIME_SYNC_WAIT_TIMEOUT_MS   15000U
#define TIME_SYNC_TASK_STACK        3584U
#define TIME_SYNC_TASK_PRIO         4U

/* lwIP sntp_setservername 仅保存指针，必须存储在静态生命周期数组 */
static char s_servers[TIME_SYNC_MAX_SERVERS][TIME_SYNC_SERVER_MAX];
static size_t s_server_count;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_req_queue;
static esp_timer_handle_t s_rtc_timer;
static esp_event_handler_instance_t s_sntp_evt_inst;
static time_sync_notify_cb_t s_notify_cb;
static bool s_inited;

static time_sync_status_t s_status = {
    .state = TIME_INVALID,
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

bool time_sync_should_write_rtc(bool rtc_integrity_ok,
                                int64_t rtc_epoch,
                                int64_t now_epoch,
                                int64_t last_rtc_write_unix)
{
    if (now_epoch < TIME_SYNC_VALID_EPOCH) {
        return false;
    }
    if (!rtc_integrity_ok || rtc_epoch < TIME_SYNC_VALID_EPOCH) {
        return true;
    }
    if (last_rtc_write_unix <= 0) {
        return true;
    }
    int64_t diff = now_epoch - rtc_epoch;
    if (diff < 0) {
        diff = -diff;
    }
    if (diff >= TIME_SYNC_RTC_DRIFT_SEC) {
        return true;
    }
    if ((now_epoch - last_rtc_write_unix) >= TIME_SYNC_RTC_PERIODIC_SEC) {
        return true;
    }
    return false;
}

uint32_t time_sync_backoff_sec(uint8_t attempt)
{
    static const uint32_t k_schedule[] = { 30U, 60U, 120U, 300U, 600U };
    size_t idx = (attempt == 0U) ? 0U : (size_t)(attempt - 1U);
    if (idx >= (sizeof(k_schedule) / sizeof(k_schedule[0]))) {
        idx = (sizeof(k_schedule) / sizeof(k_schedule[0])) - 1U;
    }
    return k_schedule[idx];
}

static void restore_from_rtc(void)
{
    if (!board_rtc_is_ready()) {
        lock();
        s_status.rtc_restored = false;
        s_status.rtc_integrity_ok = false;
        s_status.state = TIME_INVALID;
        unlock();
        ESP_LOGW(TAG, "RTC 读取跳过：硬件 RTC 未就绪，进入 TIME_INVALID");
        return;
    }

    struct tm rtc_tm = {0};
    bool integrity_ok = false;
    esp_err_t err = board_rtc_get_time(&rtc_tm, &integrity_ok);
    time_t epoch = 0;

    if (err != ESP_OK || !time_sync_validate_rtc_tm(&rtc_tm, integrity_ok, &epoch)) {
        lock();
        s_status.rtc_restored = false;
        s_status.rtc_integrity_ok = false;
        s_status.state = TIME_INVALID;
        unlock();
        ESP_LOGW(TAG, "RTC 读取无效（err=%s, integrity=%d），进入等待 SNTP 校时",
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
        s_status.rtc_integrity_ok = true;
        s_status.state = TIME_RESTORED_FROM_RTC;
        unlock();
        ESP_LOGI(TAG, "RTC 读取成功并恢复系统时间：%04d-%02d-%02d %02d:%02d:%02d CST",
                 rtc_tm.tm_year + 1900, rtc_tm.tm_mon + 1, rtc_tm.tm_mday,
                 rtc_tm.tm_hour, rtc_tm.tm_min, rtc_tm.tm_sec);
    } else {
        lock();
        s_status.rtc_restored = false;
        s_status.rtc_integrity_ok = integrity_ok;
        s_status.state = TIME_INVALID;
        unlock();
        ESP_LOGW(TAG, "settimeofday 恢复 RTC 时间失败");
    }
}

/* 在独立定时器上下文中按需写入 RTC，避免占用 lwIP / sys_evt 线程做 I2C 事务 */
static void rtc_write_timer_cb(void *arg)
{
    (void)arg;
    if (!board_rtc_is_ready()) {
        ESP_LOGW(TAG, "RTC 写入跳过：硬件 RTC 未就绪");
        return;
    }

    time_t now = time(NULL);
    if ((int64_t)now < TIME_SYNC_VALID_EPOCH) {
        return;
    }

    struct tm rtc_tm = {0};
    bool rtc_ok = false;
    time_t rtc_epoch = 0;
    bool rtc_valid = (board_rtc_get_time(&rtc_tm, &rtc_ok) == ESP_OK) &&
                     time_sync_validate_rtc_tm(&rtc_tm, rtc_ok, &rtc_epoch);

    lock();
    int64_t last_write = s_status.last_rtc_write_unix;
    unlock();

    if (!time_sync_should_write_rtc(rtc_valid, (int64_t)rtc_epoch, (int64_t)now, last_write)) {
        ESP_LOGD(TAG, "RTC 偏差小于 %lld 秒，跳过写入", (long long)TIME_SYNC_RTC_DRIFT_SEC);
        return;
    }

    struct tm local = {0};
    localtime_r(&now, &local);

    esp_err_t err = board_rtc_set_time(&local);
    if (err == ESP_OK) {
        lock();
        s_status.last_rtc_write_unix = (int64_t)now;
        s_status.rtc_integrity_ok = true;
        unlock();
        ESP_LOGI(TAG, "RTC 写入成功：%04d-%02d-%02d %02d:%02d:%02d CST",
                 local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 local.tm_hour, local.tm_min, local.tm_sec);
    } else {
        ESP_LOGW(TAG, "RTC 写入失败: %s", esp_err_to_name(err));
    }
}

static void on_sntp_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base != NETIF_SNTP_EVENT || id != NETIF_SNTP_TIME_SYNC) {
        return;
    }

    const esp_netif_sntp_time_sync_t *evt = (const esp_netif_sntp_time_sync_t *)data;
    time_t now = (evt != NULL && evt->tv.tv_sec >= TIME_SYNC_VALID_EPOCH)
                     ? evt->tv.tv_sec
                     : time(NULL);

    struct tm local = {0};
    localtime_r(&now, &local);

    time_sync_notify_cb_t cb = NULL;
    lock();
    s_status.state = TIME_SYNCED;
    s_status.last_sync_unix = (int64_t)now;
    s_status.sync_success_count++;
    s_status.retry_attempt = 0U;
    cb = s_notify_cb;
    unlock();

    ESP_LOGI(TAG, "SNTP 同步成功：%04d-%02d-%02d %02d:%02d:%02d CST (Unix=%lld)",
             local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
             local.tm_hour, local.tm_min, local.tm_sec, (long long)now);

    if (s_rtc_timer != NULL) {
        (void)esp_timer_stop(s_rtc_timer);
        (void)esp_timer_start_once(s_rtc_timer, 10ULL * 1000ULL);
    }
    if (cb != NULL) {
        cb((int64_t)now);
    }
}

static void time_sync_worker(void *arg)
{
    (void)arg;
    uint8_t cmd = 0;
    TickType_t wait_ticks = portMAX_DELAY;

    for (;;) {
        BaseType_t got = xQueueReceive(s_req_queue, &cmd, wait_ticks);
        if (got == pdTRUE) {
            lock();
            s_status.retry_attempt = 0U;
            unlock();
        }

        lock();
        if (s_status.state != TIME_SYNCED) {
            s_status.state = TIME_SYNCING;
        }
        uint8_t attempt = (uint8_t)(s_status.retry_attempt + 1U);
        unlock();

        /* 排空旧信号量，随后按不重建 SNTP 实例的方式重新触发校时 */
        (void)esp_netif_sntp_sync_wait(0);
        ESP_LOGI(TAG, "SNTP 请求开始（attempt=%u, primary=%s）",
                 (unsigned)attempt, s_servers[0]);

        esp_err_t start_err = esp_netif_sntp_start();
        esp_err_t sync_err = (start_err == ESP_OK)
                                 ? esp_netif_sntp_sync_wait(pdMS_TO_TICKS(TIME_SYNC_WAIT_TIMEOUT_MS))
                                 : start_err;

        if (sync_err == ESP_OK) {
            wait_ticks = portMAX_DELAY;
            continue;
        }

        uint32_t delay_s = time_sync_backoff_sec(attempt);
        lock();
        s_status.sync_fail_count++;
        if (s_status.retry_attempt < UINT8_MAX) {
            s_status.retry_attempt++;
        }
        if (s_status.state != TIME_SYNCED) {
            s_status.state = TIME_SYNC_FAILED;
        }
        unlock();

        ESP_LOGW(TAG, "SNTP 同步失败 (%s)，%u 秒后退避重试",
                 esp_err_to_name(sync_err), (unsigned)delay_s);
        wait_ticks = pdMS_TO_TICKS(delay_s * 1000U);
    }
}

esp_err_t time_sync_init_servers(const char *const *servers, size_t count, const char *tz)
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
    if (s_req_queue == NULL) {
        s_req_queue = xQueueCreate(2, sizeof(uint8_t));
        if (s_req_queue == NULL) {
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

    memset(s_servers, 0, sizeof(s_servers));
    s_server_count = 0U;
    size_t max_allowed = (size_t)CONFIG_LWIP_SNTP_MAX_SERVERS;
    if (max_allowed == 0U || max_allowed > TIME_SYNC_MAX_SERVERS) {
        max_allowed = (max_allowed == 0U) ? 1U : TIME_SYNC_MAX_SERVERS;
    }

    if (servers != NULL) {
        for (size_t i = 0; i < count && s_server_count < max_allowed; i++) {
            if (servers[i] == NULL || servers[i][0] == '\0') {
                continue;
            }
            bool dup = false;
            for (size_t j = 0; j < s_server_count; j++) {
                if (strcmp(s_servers[j], servers[i]) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                snprintf(s_servers[s_server_count], sizeof(s_servers[0]), "%s", servers[i]);
                s_server_count++;
            }
        }
    }
    if (s_server_count == 0U) {
        snprintf(s_servers[0], sizeof(s_servers[0]), "%s", TIME_SYNC_DEFAULT_SERVER);
        s_server_count = 1U;
    }

    lock();
    snprintf(s_status.server, sizeof(s_status.server), "%s", s_servers[0]);
    unlock();

    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(0, {0});
    cfg.smooth_sync = false;
    cfg.server_from_dhcp = false;
    cfg.wait_for_sync = true;
    cfg.start = false; /* 等 Wi-Fi GOT_IP 后由 worker 主动启动 */
    cfg.num_of_servers = s_server_count;
    for (size_t i = 0; i < s_server_count; i++) {
        cfg.servers[i] = s_servers[i];
    }

    err = esp_netif_sntp_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SNTP 初始化失败: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_handler_instance_register(NETIF_SNTP_EVENT, NETIF_SNTP_TIME_SYNC,
                                              on_sntp_event, NULL, &s_sntp_evt_inst);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "注册 NETIF_SNTP_TIME_SYNC 事件失败: %s", esp_err_to_name(err));
        return err;
    }

    if (xTaskCreate(time_sync_worker, "time_sync", TIME_SYNC_TASK_STACK,
                    NULL, TIME_SYNC_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "创建 SNTP 后台任务失败");
        return ESP_ERR_NO_MEM;
    }

    s_inited = true;
    ESP_LOGI(TAG, "SNTP 初始化成功：servers=%u (%s), TZ=%s",
             (unsigned)s_server_count, s_servers[0], s_status.tz);
    return ESP_OK;
}

esp_err_t time_sync_init(const char *server, const char *tz)
{
    const char *list[1] = {
        (server != NULL && server[0] != '\0') ? server : TIME_SYNC_DEFAULT_SERVER,
    };
    return time_sync_init_servers(list, 1U, tz);
}

void time_sync_set_notify_cb(time_sync_notify_cb_t cb)
{
    lock();
    s_notify_cb = cb;
    unlock();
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
    if (!s_inited || s_req_queue == NULL) {
        return;
    }
    uint8_t cmd = 1U;
    (void)xQueueSend(s_req_queue, &cmd, 0);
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
    case TIME_INVALID:           return "等待校时";
    case TIME_RESTORED_FROM_RTC: return "已从RTC恢复";
    case TIME_SYNCING:           return "校时中";
    case TIME_SYNCED:            return "已同步";
    case TIME_SYNC_FAILED:       return "校时失败";
    default:                     return "未知";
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
