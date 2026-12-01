/*
 * 异步股票行情服务
 *
 * - 所有 HTTPS 请求与 cJSON 解析均在后台任务执行，UI 只读快照与投递异步命令。
 * - 默认标的 SSE:000001（上证指数），支持 /v1/market/lookup 解析与歧义候选确认。
 * - 仅在股票页面活跃（visible & !suspended）时按开盘 15s / 休市 120s 周期轮询。
 */

#include "market_service.h"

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

static const char *TAG = "market_svc";

#define MARKET_TASK_STACK       6144U
#define MARKET_TASK_PRIO        4U
#define MARKET_QUEUE_LEN        6U
#define MARKET_LOOP_POLL_MS     (5U * 1000U)
#define MARKET_ERROR_RETRY_US   (45LL * 1000000LL)
#define MARKET_PATH_MAX         96U

typedef enum {
    CMD_REFRESH = 0,
    CMD_SET_INSTRUMENT,
    CMD_LOOKUP_CODE,
} market_cmd_type_t;

typedef struct {
    market_cmd_type_t type;
    char arg[API_INSTRUMENT_MAX];
} market_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static bool s_active_polling;
static market_snapshot_t s_snap;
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

static char *alloc_json_buf(size_t size)
{
    char *buf = (char *)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        buf = (char *)malloc(size);
    }
    return buf;
}

static void perform_quote_fetch(void)
{
    char instrument[API_INSTRUMENT_MAX] = {0};

    lock();
    snprintf(instrument, sizeof(instrument), "%s", s_snap.instrument);
    if (!api_client_is_configured()) {
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_UNCONFIGURED, 0, NULL,
                                    current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }
    unlock();

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        lock();
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_OFFLINE, 0, NULL,
                                    current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    if (!market_instrument_is_valid(instrument)) {
        lock();
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_INVALID_INSTRUMENT, 0, NULL,
                                    current_unix_now(), esp_timer_get_time());
        unlock();
        return;
    }

    char path[MARKET_PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s?instrument=%s", API_PATH_MARKET_QUOTE, instrument);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return;
    }

    size_t buf_size = MARKET_MAX_BODY_BYTES + 1U;
    char *body = alloc_json_buf(buf_size);
    if (body == NULL) {
        ESP_LOGE(TAG, "分配行情响应缓冲失败");
        return;
    }

    s_last_attempt_mono_us = esp_timer_get_time();

    api_client_result_t res = {0};
    esp_err_t err = api_client_get(path, body, buf_size, &res);

    api_quote_t parsed = {0};
    bool parse_ok = false;
    if (err == ESP_OK && !res.truncated && res.body_len > 0) {
        parse_ok = market_parse_quote_json(body, (size_t)res.body_len, &parsed);
    }

    free(body);
    body = NULL;

    market_fetch_outcome_t outcome = market_classify_http_result(
        (int)err, res.http_status, res.truncated, res.tls_error, parse_ok);

    lock();
    if (strcmp(s_snap.instrument, instrument) == 0) {
        market_snapshot_apply_fetch(&s_snap, outcome, res.http_status,
                                    (outcome == MARKET_FETCH_OK) ? &parsed : NULL,
                                    current_unix_now(), esp_timer_get_time());
    }
    unlock();

    if (outcome == MARKET_FETCH_OK) {
        ESP_LOGD(TAG, "行情已更新: %s (%s) last=%ld change=%ld open=%d delayed=%d",
                 parsed.instrument, parsed.name,
                 (long)parsed.last, (long)parsed.change,
                 parsed.market_open ? 1 : 0, parsed.delayed ? 1 : 0);
    } else {
        ESP_LOGW(TAG, "行情拉取失败: inst=%s outcome=%d http=%d",
                 instrument, (int)outcome, res.http_status);
    }
}

static void perform_lookup_code(const char *code)
{
    if (!market_code_is_valid(code)) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "代码格式无效");
        unlock();
        return;
    }

    if (!api_client_is_configured()) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "未配置后端网关");
        unlock();
        return;
    }

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "请先连接 Wi-Fi");
        unlock();
        return;
    }

    char path[MARKET_PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s?code=%s", API_PATH_MARKET_LOOKUP, code);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return;
    }

    size_t buf_size = MARKET_MAX_BODY_BYTES + 1U;
    char *body = alloc_json_buf(buf_size);
    if (body == NULL) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "内存不足");
        unlock();
        return;
    }

    api_client_result_t res = {0};
    esp_err_t err = api_client_get(path, body, buf_size, &res);

    market_lookup_result_t lookup = {0};
    bool parse_ok = (err == ESP_OK && !res.truncated && res.body_len > 0) &&
                    market_parse_lookup_json(body, (size_t)res.body_len, &lookup);

    free(body);
    body = NULL;

    if (res.http_status == 404) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_NOT_FOUND;
        s_snap.lookup_candidate_count = 0U;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "未找到匹配股票");
        unlock();
        return;
    }

    if (err != ESP_OK || res.http_status < 200 || res.http_status >= 300 || !parse_ok) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        s_snap.lookup_candidate_count = 0U;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg),
                 res.tls_error ? "安全校验失败" : "查询失败，请重试");
        unlock();
        return;
    }

    if (lookup.ambiguous) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_AMBIGUOUS;
        s_snap.lookup_candidate_count = lookup.candidate_count;
        memcpy(s_snap.lookup_candidates, lookup.candidates,
               sizeof(s_snap.lookup_candidates));
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "发现多个市场，请点选确认");
        unlock();
        return;
    }

    (void)settings_store_save_market_instrument(lookup.single.instrument);

    lock();
    market_snapshot_init(&s_snap, lookup.single.instrument, api_client_is_configured());
    s_snap.lookup_state = MARKET_LOOKUP_IDLE;
    s_snap.lookup_msg[0] = '\0';
    unlock();
    s_last_attempt_mono_us = 0;

    perform_quote_fetch();
}

static bool should_auto_fetch(bool was_connected, bool now_connected, int64_t now_mono_us)
{
    if (!api_client_is_configured() || !now_connected) {
        return false;
    }

    lock();
    bool active = s_active_polling;
    bool has_data = s_snap.has_data;
    bool stale = s_snap.stale;
    bool market_open = has_data && s_snap.data.market_open;
    int64_t fetched_mono = s_snap.fetched_at_mono_us;
    unlock();

    if (!active) {
        return false;
    }

    if (!was_connected && (!has_data || stale)) {
        return true;
    }

    if (!has_data) {
        return (s_last_attempt_mono_us == 0) ||
               ((now_mono_us - s_last_attempt_mono_us) >= MARKET_ERROR_RETRY_US);
    }

    int64_t interval_us = (int64_t)(market_open ? MARKET_REFRESH_OPEN_SEC : MARKET_REFRESH_CLOSED_SEC) * 1000000LL;
    if ((now_mono_us - fetched_mono) >= interval_us) {
        return (s_last_attempt_mono_us == 0) ||
               ((now_mono_us - s_last_attempt_mono_us) >= interval_us);
    }
    return false;
}

static void market_worker(void *arg)
{
    (void)arg;
    bool was_connected = false;
    market_cmd_t cmd;

    for (;;) {
        BaseType_t got = xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(MARKET_LOOP_POLL_MS));
        wifi_mgr_status_t wifi = {0};
        wifi_manager_get_status(&wifi);
        int64_t now_mono = esp_timer_get_time();

        if (got == pdTRUE) {
            if (cmd.type == CMD_SET_INSTRUMENT) {
                if (market_instrument_is_valid(cmd.arg)) {
                    (void)settings_store_save_market_instrument(cmd.arg);
                    lock();
                    market_snapshot_init(&s_snap, cmd.arg, api_client_is_configured());
                    unlock();
                    s_last_attempt_mono_us = 0;
                    perform_quote_fetch();
                }
            } else if (cmd.type == CMD_LOOKUP_CODE) {
                perform_lookup_code(cmd.arg);
            } else {
                perform_quote_fetch();
            }
        } else if (should_auto_fetch(was_connected, wifi.connected, now_mono)) {
            perform_quote_fetch();
        }

        was_connected = wifi.connected;
    }
}

esp_err_t market_service_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(MARKET_QUEUE_LEN, sizeof(market_cmd_t));
    if (s_lock == NULL || s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    app_settings_t settings;
    settings_store_get(&settings);
    market_snapshot_init(&s_snap, settings.market_instrument, api_client_is_configured());

    if (xTaskCreate(market_worker, "market_svc", MARKET_TASK_STACK,
                    NULL, MARKET_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "股票行情服务已启动：默认标的=%s", s_snap.instrument);
    return ESP_OK;
}

void market_service_get_snapshot(market_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        memset(out, 0, sizeof(*out));
        snprintf(out->instrument, sizeof(out->instrument), "%s", MARKET_DEFAULT_INSTRUMENT);
        out->status = MARKET_STATUS_UNCONFIGURED;
        return;
    }

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    int64_t now_unix = current_unix_now();
    int64_t now_mono = esp_timer_get_time();

    lock();
    market_snapshot_refresh_derived(&s_snap, wifi.connected, now_unix, now_mono);
    *out = s_snap;
    unlock();
}

void market_service_set_active_polling(bool active)
{
    if (!s_ready) {
        return;
    }

    lock();
    bool became_active = (!s_active_polling && active);
    s_active_polling = active;
    unlock();

    if (became_active) {
        (void)market_service_request_refresh();
    }
}

esp_err_t market_service_request_refresh(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    market_cmd_t cmd = { .type = CMD_REFRESH };
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t market_service_set_instrument(const char *instrument)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!market_instrument_is_valid(instrument)) {
        return ESP_ERR_INVALID_ARG;
    }
    market_cmd_t cmd = { .type = CMD_SET_INSTRUMENT };
    snprintf(cmd.arg, sizeof(cmd.arg), "%s", instrument);
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t market_service_lookup_code(const char *code)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!market_code_is_valid(code)) {
        lock();
        s_snap.lookup_state = MARKET_LOOKUP_ERROR;
        snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "请输入有效代码");
        unlock();
        return ESP_ERR_INVALID_ARG;
    }

    lock();
    s_snap.lookup_state = MARKET_LOOKUP_BUSY;
    s_snap.lookup_candidate_count = 0U;
    snprintf(s_snap.lookup_msg, sizeof(s_snap.lookup_msg), "正在查询 %s...", code);
    unlock();

    market_cmd_t cmd = { .type = CMD_LOOKUP_CODE };
    snprintf(cmd.arg, sizeof(cmd.arg), "%s", code);
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

void market_service_clear_lookup_state(void)
{
    if (!s_ready) {
        return;
    }
    lock();
    s_snap.lookup_state = MARKET_LOOKUP_IDLE;
    s_snap.lookup_candidate_count = 0U;
    s_snap.lookup_msg[0] = '\0';
    unlock();
}
