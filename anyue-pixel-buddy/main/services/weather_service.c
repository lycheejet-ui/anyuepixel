/*
 * 异步天气服务
 *
 * - 所有 HTTPS 请求与 JSON 解析均在独立后台任务中执行，UI 任务仅读取快照或投递命令。
 * - 刷新周期 30 分钟，联网恢复且无缓存或过期时自动拉取。
 * - 断网、HTTP 错误、证书校验失败或解析异常时保留最近一次有效缓存，并标注过期/离线状态。
 */

#include "weather_service.h"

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
#include "settings_store.h"
#include "time_sync.h"
#include "wifi_manager.h"

static const char *TAG = "weather_svc";

#define WEATHER_TASK_STACK          6144U
#define WEATHER_TASK_PRIO           4U
#define WEATHER_QUEUE_LEN           4U
#define WEATHER_LOOP_POLL_MS        (30U * 1000U)
#define WEATHER_ERROR_RETRY_US      (60LL * 1000000LL)
#define WEATHER_REFRESH_US          ((int64_t)WEATHER_REFRESH_INTERVAL_SEC * 1000000LL)
#define WEATHER_PATH_MAX            96U

typedef enum {
    CMD_REFRESH = 0,
    CMD_SET_CITY,
} weather_cmd_type_t;

typedef struct {
    weather_cmd_type_t type;
    char city_id[API_CITY_MAX];
} weather_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static weather_snapshot_t s_snap;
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

static int64_t current_unix_now(void)
{
    return time_sync_is_valid() ? (int64_t)time(NULL) : 0LL;
}

static void perform_fetch(void)
{
    char city[API_CITY_MAX] = {0};

    lock();
    snprintf(city, sizeof(city), "%s", s_snap.city_id);
    if (!api_client_is_configured()) {
        weather_snapshot_apply_fetch(&s_snap, WEATHER_FETCH_UNCONFIGURED, 0, NULL,
                                     current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }
    unlock();

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, WEATHER_FETCH_OFFLINE, 0, NULL,
                                     current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    if (!weather_city_id_is_valid(city)) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, WEATHER_FETCH_INVALID_CITY, 0, NULL,
                                     current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    char path[WEATHER_PATH_MAX];
    int written = snprintf(path, sizeof(path), "%s?city_id=%s", API_PATH_WEATHER, city);
    if (written <= 0 || (size_t)written >= sizeof(path)) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, WEATHER_FETCH_INVALID_CITY, 0, NULL,
                                     current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    size_t buf_size = WEATHER_MAX_BODY_BYTES + 1U;
    char *body = (char *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (body == NULL) {
        body = (char *)malloc(buf_size);
    }
    if (body == NULL) {
        ESP_LOGE(TAG, "分配天气响应缓冲失败");
        lock();
        weather_snapshot_apply_fetch(&s_snap, WEATHER_FETCH_NETWORK, 0, NULL,
                                     current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    s_last_attempt_mono_us = esp_timer_get_time();

    api_client_result_t res = {0};
    esp_err_t err = api_client_get(path, body, buf_size, &res);

    api_weather_t parsed = {0};
    bool parse_ok = false;
    if (err == ESP_OK && !res.truncated && res.body_len > 0) {
        parse_ok = weather_parse_json(body, (size_t)res.body_len, &parsed);
    }

    /* 解析完毕立刻释放原始 JSON 缓冲 */
    free(body);
    body = NULL;

    weather_fetch_outcome_t outcome = weather_classify_http_result(
        (int)err, res.http_status, res.truncated, res.tls_error, parse_ok);

    int64_t now_unix = current_unix_now();
    int64_t now_mono = esp_timer_get_time();

    lock();
    weather_snapshot_apply_fetch(&s_snap, outcome, res.http_status,
                                 (outcome == WEATHER_FETCH_OK) ? &parsed : NULL,
                                 now_unix, now_mono);
    unlock();

    if (outcome == WEATHER_FETCH_OK) {
        ESP_LOGI(TAG, "天气已更新：%s %s %d°C（体感 %d°C，湿度 %u%%）",
                 parsed.city_name, parsed.condition,
                 (int)parsed.temp_c, (int)parsed.feels_like_c, (unsigned)parsed.humidity_pct);
    } else {
        ESP_LOGW(TAG, "天气拉取失败：city=%s, outcome=%d, http=%d",
                 city, (int)outcome, res.http_status);
    }
}

static bool should_auto_fetch(bool was_connected, bool now_connected, int64_t now_mono_us)
{
    if (!api_client_is_configured() || !now_connected) {
        return false;
    }

    lock();
    bool has_data = s_snap.has_data;
    bool stale = s_snap.stale;
    weather_err_t last_err = s_snap.last_err;
    int64_t fetched_mono = s_snap.fetched_at_mono_us;
    unlock();

    if (!was_connected && (!has_data || stale)) {
        return true;
    }

    if (!has_data) {
        return (s_last_attempt_mono_us == 0) ||
               ((now_mono_us - s_last_attempt_mono_us) >= WEATHER_ERROR_RETRY_US);
    }

    if ((now_mono_us - fetched_mono) >= WEATHER_REFRESH_US) {
        if (last_err == WEATHER_ERR_NONE ||
            (now_mono_us - s_last_attempt_mono_us) >= WEATHER_ERROR_RETRY_US) {
            return true;
        }
    }
    return false;
}

static void weather_worker(void *arg)
{
    (void)arg;
    bool was_connected = false;
    weather_cmd_t cmd;

    for (;;) {
        BaseType_t got = xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(WEATHER_LOOP_POLL_MS));
        wifi_mgr_status_t wifi = {0};
        wifi_manager_get_status(&wifi);
        int64_t now_mono = esp_timer_get_time();

        if (got == pdTRUE) {
            if (cmd.type == CMD_SET_CITY) {
                lock();
                weather_snapshot_init(&s_snap, cmd.city_id, api_client_is_configured());
                unlock();
                s_last_attempt_mono_us = 0;
            }
            perform_fetch();
        } else if (should_auto_fetch(was_connected, wifi.connected, now_mono)) {
            perform_fetch();
        }

        was_connected = wifi.connected;
    }
}

esp_err_t weather_service_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(WEATHER_QUEUE_LEN, sizeof(weather_cmd_t));
    if (s_lock == NULL || s_queue == NULL) {
        ESP_LOGE(TAG, "创建天气服务同步对象失败");
        return ESP_ERR_NO_MEM;
    }

    app_settings_t settings;
    settings_store_get(&settings);
    weather_snapshot_init(&s_snap, settings.weather_city_id, api_client_is_configured());

    if (xTaskCreate(weather_worker, "weather_svc", WEATHER_TASK_STACK, NULL, WEATHER_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "创建天气后台任务失败");
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "天气服务已启动：默认城市=%s，周期=%d 分钟",
             s_snap.city_id, WEATHER_REFRESH_INTERVAL_SEC / 60);
    return ESP_OK;
}

void weather_service_get_snapshot(weather_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }

    wifi_mgr_status_t wifi = {0};
    if (wifi_manager_is_ready()) {
        wifi_manager_get_status(&wifi);
    }

    int64_t now_unix = current_unix_now();
    int64_t now_mono = esp_timer_get_time();

    lock();
    weather_snapshot_refresh_derived(&s_snap, wifi.connected, now_unix, now_mono);
    *out = s_snap;
    unlock();
}

esp_err_t weather_service_request_refresh(void)
{
    if (!s_ready || s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    weather_cmd_t cmd = {
        .type = CMD_REFRESH,
    };
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t weather_service_set_city(const char *city_id)
{
    if (!s_ready || s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!weather_city_id_is_valid(city_id)) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = settings_store_save_city_id(city_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "持久化城市失败: %s", esp_err_to_name(err));
    }

    weather_cmd_t cmd = {
        .type = CMD_SET_CITY,
    };
    snprintf(cmd.city_id, sizeof(cmd.city_id), "%s", city_id);
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}
