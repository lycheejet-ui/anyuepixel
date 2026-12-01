/*
 * 异步日历与权威黄历服务
 *
 * - 在后台任务按 Asia/Shanghai 当前日期请求 GET /v1/calendar?date=YYYY-MM-DD&tz=Asia/Shanghai。
 * - 日期切换时自动清理前一日旧宜忌；未配置、断网、时间未同步或请求失败时保持 UNAVAILABLE，绝不伪造。
 */

#include "calendar_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "api_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "time_sync.h"
#include "wifi_manager.h"

static const char *TAG = "calendar_svc";

#define CALENDAR_TASK_STACK      5120U
#define CALENDAR_TASK_PRIO       3U
#define CALENDAR_QUEUE_LEN       4U
#define CALENDAR_POLL_MS         (30U * 1000U)
#define CALENDAR_RETRY_US        (120LL * 1000000LL)
#define CALENDAR_PATH_MAX        96U

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static calendar_snapshot_t s_snap;
static int64_t s_last_attempt_mono_us;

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

static bool get_today_key(char *out, size_t out_size)
{
    struct tm now_tm = {0};
    if (time_sync_get_local(&now_tm) != ESP_OK) {
        return false;
    }
    return calendar_date_key_from_tm(&now_tm, out, out_size);
}

static void perform_fetch(void)
{
    char today[16] = {0};
    if (!get_today_key(today, sizeof(today))) {
        return;
    }

    lock();
    if (strcmp(s_snap.date, today) != 0) {
        memset(&s_snap, 0, sizeof(s_snap));
        snprintf(s_snap.date, sizeof(s_snap.date), "%s", today);
        s_snap.status = CALENDAR_ALMANAC_UNAVAILABLE;
    }
    bool configured = api_client_is_configured();
    unlock();

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!configured || !wifi.connected) {
        return;
    }

    char path[CALENDAR_PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s?date=%s&tz=Asia%%2FShanghai",
                     API_PATH_CALENDAR, today);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return;
    }

    size_t buf_size = CALENDAR_MAX_BODY_BYTES + 1U;
    char *body = (char *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (body == NULL) {
        body = (char *)malloc(buf_size);
    }
    if (body == NULL) {
        return;
    }

    lock();
    if (!s_snap.has_data) {
        s_snap.status = CALENDAR_ALMANAC_LOADING;
    }
    unlock();

    s_last_attempt_mono_us = esp_timer_get_time();

    api_client_result_t res = {0};
    esp_err_t err = api_client_get(path, body, buf_size, &res);

    api_almanac_t parsed = {0};
    bool ok = (err == ESP_OK && !res.truncated &&
               res.http_status >= 200 && res.http_status < 300 &&
               calendar_parse_almanac_json(body, (size_t)res.body_len, &parsed) &&
               strcmp(parsed.date, today) == 0);

    free(body);
    body = NULL;

    lock();
    if (ok) {
        s_snap.data = parsed;
        snprintf(s_snap.date, sizeof(s_snap.date), "%s", today);
        s_snap.has_data = true;
        s_snap.status = CALENDAR_ALMANAC_OK;
        ESP_LOGI(TAG, "权威黄历已同步: %s 宜[%s] 忌[%s]",
                 parsed.date, parsed.yi, parsed.ji);
    } else if (!s_snap.has_data || strcmp(s_snap.date, today) != 0) {
        s_snap.has_data = false;
        s_snap.status = CALENDAR_ALMANAC_UNAVAILABLE;
    }
    unlock();
}

static bool should_auto_fetch(bool was_connected, bool now_connected, int64_t now_mono_us)
{
    if (!api_client_is_configured() || !now_connected) {
        return false;
    }

    char today[16] = {0};
    if (!get_today_key(today, sizeof(today))) {
        return false;
    }

    lock();
    bool date_changed = (strcmp(s_snap.date, today) != 0);
    bool has_data = s_snap.has_data && !date_changed;
    unlock();

    if (date_changed) {
        return true;
    }
    if (!was_connected && !has_data) {
        return true;
    }
    if (!has_data) {
        return (s_last_attempt_mono_us == 0) ||
               ((now_mono_us - s_last_attempt_mono_us) >= CALENDAR_RETRY_US);
    }
    return false;
}

static void calendar_worker(void *arg)
{
    (void)arg;
    bool was_connected = false;
    uint8_t cmd = 0;

    for (;;) {
        BaseType_t got = xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(CALENDAR_POLL_MS));
        wifi_mgr_status_t wifi = {0};
        wifi_manager_get_status(&wifi);
        int64_t now_mono = esp_timer_get_time();

        if (got == pdTRUE || should_auto_fetch(was_connected, wifi.connected, now_mono)) {
            perform_fetch();
        }
        was_connected = wifi.connected;
    }
}

esp_err_t calendar_service_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(CALENDAR_QUEUE_LEN, sizeof(uint8_t));
    if (s_lock == NULL || s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.status = CALENDAR_ALMANAC_UNAVAILABLE;

    if (xTaskCreate(calendar_worker, "calendar_svc", CALENDAR_TASK_STACK,
                    NULL, CALENDAR_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "日历黄历服务已启动（1900-2100 离线农历 + 权威宜忌同步）");
    return ESP_OK;
}

void calendar_service_get_snapshot(calendar_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        memset(out, 0, sizeof(*out));
        out->status = CALENDAR_ALMANAC_UNAVAILABLE;
        return;
    }

    char today[16] = {0};
    bool has_today = get_today_key(today, sizeof(today));

    lock();
    if (has_today && strcmp(s_snap.date, today) != 0) {
        memset(&s_snap, 0, sizeof(s_snap));
        snprintf(s_snap.date, sizeof(s_snap.date), "%s", today);
        s_snap.status = CALENDAR_ALMANAC_UNAVAILABLE;
    }
    *out = s_snap;
    unlock();
}

esp_err_t calendar_service_request_refresh(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t cmd = 1;
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}
