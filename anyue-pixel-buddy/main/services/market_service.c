/*
 * 异步 DataBull 股票行情后台服务实现
 */

#include "market_service.h"
#include "api_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "databull_config.h"
#include "databull_http.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "settings_store.h"

static const char *TAG = "market_svc";

static const char *api_cfg_stock_token(void)
{
    static char token[API_CFG_KEY_MAX];
    api_cfg_t cfg;
    api_config_get(API_SVC_STOCK, &cfg);
    snprintf(token, sizeof(token), "%s", cfg.key);
    return token;
}

#define MARKET_TASK_STACK       8192U
#define MARKET_TASK_PRIO        4U
#define MARKET_QUEUE_LEN        8U
#define MARKET_LOOP_WAIT_MS     1000U
#define MARKET_NVS_NAMESPACE    "market_db"
#define MARKET_NVS_KEY          "tick_v1"

typedef enum {
    CMD_ENTER = 0,
    CMD_LEAVE,
    CMD_WIFI_CONNECTED,
    CMD_REFRESH,
} market_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static market_snapshot_t s_snap;
static market_scheduler_t s_sched;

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

static bool query_wifi_connected(void)
{
    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    return wifi.connected;
}

static char *alloc_json_buf(size_t size)
{
    char *buf = (char *)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        buf = (char *)malloc(size);
    }
    return buf;
}

static bool load_cache_from_nvs(market_quote_t *out_quote)
{
    if (out_quote == NULL) {
        return false;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(MARKET_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }

    market_nvs_blob_t blob;
    size_t len = sizeof(blob);
    err = nvs_get_blob(handle, MARKET_NVS_KEY, &blob, &len);
    nvs_close(handle);

    if (err != ESP_OK || len != sizeof(blob)) {
        return false;
    }

    return market_cache_decode(&blob, out_quote);
}

static void save_cache_to_nvs(const market_quote_t *quote)
{
    market_nvs_blob_t blob;
    if (!market_cache_encode(quote, &blob)) {
        return;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(MARKET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "打开行情 NVS 命名空间失败: %s", esp_err_to_name(err));
        return;
    }

    err = nvs_set_blob(handle, MARKET_NVS_KEY, &blob, sizeof(blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "写入行情 NVS 缓存失败: %s", esp_err_to_name(err));
    }
}


static void resolve_instrument(char *symbol, size_t sym_cap,
                               char *tick_type, size_t type_cap,
                               char *display, size_t disp_cap)
{
    app_settings_t cfg;
    settings_store_get(&cfg);
    const char *instr = cfg.market_instrument;
    const char *colon = strchr(instr, ':');
    const char *sym = (colon != NULL) ? colon + 1 : instr;
    if (sym[0] == '\0') {
        sym = DATABULL_DEFAULT_SYMBOL;
    }
    snprintf(symbol, sym_cap, "%s", sym);

    const char *name = NULL;
    const char *type = "stock";
    if (strcmp(instr, "SSE:000001") == 0) {
        name = "上证指数"; type = "index";
    } else if (strcmp(instr, "SZSE:399001") == 0) {
        name = "深证成指"; type = "index";
    } else if (strcmp(instr, "SZSE:399006") == 0) {
        name = "创业板指"; type = "index";
    } else if (strcmp(instr, "SSE:000300") == 0) {
        name = "沪深300"; type = "index";
    }
    if (name == NULL) {
        snprintf(display, disp_cap, "A股 %s", sym);
    } else {
        snprintf(display, disp_cap, "%s", name);
    }
    snprintf(tick_type, type_cap, "%s", type);
}

static void perform_tick_fetch(void)
{
    lock();
    if (!s_sched.token_configured) {
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_NOT_CONFIGURED,
                                    0, 0U, NULL, esp_timer_get_time());
        unlock();
        return;
    }
    if (s_sched.in_flight) {
        unlock();
        return;
    }
    if (!query_wifi_connected()) {
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_OFFLINE,
                                    0, 0U, NULL, esp_timer_get_time());
        unlock();
        return;
    }
    market_scheduler_mark_started(&s_sched);
    market_snapshot_set_connecting(&s_snap);
    unlock();

    size_t buf_cap = MARKET_MAX_BODY_BYTES + 1U;
    char *body = alloc_json_buf(buf_cap);
    if (body == NULL) {
        int64_t mono = esp_timer_get_time();
        int64_t utc = current_unix_now();
        ESP_LOGE(TAG, "分配 DataBull 响应缓冲失败");
        lock();
        market_scheduler_mark_finished(&s_sched, MARKET_FETCH_NETWORK_ERROR, 0U, utc, mono);
        market_snapshot_apply_fetch(&s_snap, MARKET_FETCH_NETWORK_ERROR, 0, 0U, NULL, mono);
        unlock();
        return;
    }

    char symbol[16];
    char tick_type[16];
    char display_name[40];
    resolve_instrument(symbol, sizeof(symbol), tick_type, sizeof(tick_type),
                       display_name, sizeof(display_name));

    databull_http_result_t res = {0};
    size_t body_len = 0U;
    esp_err_t err = databull_http_fetch_tick(api_cfg_stock_token(),
                                             symbol, tick_type,
                                             body, buf_cap, &body_len, &res);

    int64_t now_utc = current_unix_now();
    int64_t now_mono = esp_timer_get_time();

    market_parse_result_t parse_res = MARKET_PARSE_ERROR;
    market_quote_t parsed = {0};
    if (err == ESP_OK && res.http_status == 200 && !res.truncated && !res.gzip_error) {
        parse_res = market_parse_databull_tick_json(body, body_len,
                                                    symbol, tick_type, display_name,
                                                    now_utc, &parsed);
    }

    free(body);

    market_fetch_outcome_t outcome = market_classify_http_result(
        (int)err,
        res.http_status,
        res.truncated || res.gzip_error,
        res.tls_error || res.cert_error,
        parse_res);

    lock();
    market_scheduler_mark_finished(&s_sched, outcome, res.retry_after_sec, now_utc, now_mono);
    market_snapshot_apply_fetch(&s_snap,
                                outcome,
                                res.http_status,
                                res.retry_after_sec,
                                (outcome == MARKET_FETCH_OK) ? &parsed : NULL,
                                now_mono);
    unlock();

    if (outcome == MARKET_FETCH_OK) {
        save_cache_to_nvs(&parsed);
        ESP_LOGI(TAG, "行情更新成功: %s %s price=%.2f delta=%+.2f (%.2f%%)",
                 parsed.symbol, parsed.tick_type,
                 parsed.last_price, parsed.change_amount, parsed.change_percent);
    } else {
        ESP_LOGW(TAG, "行情更新未成功: state=%s http=%d err=0x%x retry=%us",
                 market_state_badge_text(s_snap.state),
                 res.http_status,
                 (unsigned)err,
                 (unsigned)res.retry_after_sec);
    }
}

static void market_task(void *arg)
{
    (void)arg;
    market_cmd_t cmd;

    for (;;) {
        bool have_cmd = (xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(MARKET_LOOP_WAIT_MS)) == pdTRUE);
        bool wifi_ok = query_wifi_connected();
        int64_t now_utc = current_unix_now();
        int64_t now_mono = esp_timer_get_time();
        bool should_fetch = false;

        lock();
        if (have_cmd) {
            if (cmd == CMD_ENTER) {
                should_fetch = market_scheduler_on_enter(&s_sched, wifi_ok, now_utc, now_mono);
            } else if (cmd == CMD_LEAVE) {
                market_scheduler_on_leave(&s_sched);
            } else if (cmd == CMD_WIFI_CONNECTED && wifi_ok) {
                should_fetch = market_scheduler_on_wifi_connected(&s_sched, now_utc, now_mono);
            } else if (cmd == CMD_REFRESH) {
                should_fetch = wifi_ok;
            }
        } else {
            should_fetch = market_scheduler_on_tick(&s_sched, wifi_ok, now_utc, now_mono);
        }
        market_snapshot_refresh_derived(&s_snap, wifi_ok, now_utc, now_mono);
        unlock();

        if (should_fetch) {
            perform_tick_fetch();
        }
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

    bool configured = databull_token_is_valid(api_cfg_stock_token());
    bool wifi_ok = query_wifi_connected();
    market_snapshot_init(&s_snap, configured, wifi_ok);
    market_scheduler_init(&s_sched, configured);

    market_quote_t cached = {0};
    if (load_cache_from_nvs(&cached)) {
        market_snapshot_restore_cache(&s_snap, &cached);
        market_scheduler_seed_cache(&s_sched, cached.fetch_timestamp);
        ESP_LOGI(TAG, "已恢复 NVS 行情缓存: %s price=%.2f delta=%+.2f",
                 cached.symbol, cached.last_price, cached.change_amount);
    }

    BaseType_t ok = xTaskCreate(market_task,
                                "market_task",
                                MARKET_TASK_STACK,
                                NULL,
                                MARKET_TASK_PRIO,
                                NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "DataBull 行情服务已就绪: %s (%s/%s) configured=%d interval_ms=%u",
             DATABULL_DEFAULT_DISPLAY_NAME,
             DATABULL_DEFAULT_SYMBOL,
             DATABULL_DEFAULT_TICK_TYPE,
             configured ? 1 : 0,
             (unsigned)MARKET_REFRESH_INTERVAL_MS);
    return ESP_OK;
}

void market_service_get_snapshot(market_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        market_snapshot_init(out, databull_token_is_valid(api_cfg_stock_token()), false);
        return;
    }

    bool wifi_ok = query_wifi_connected();
    int64_t now_utc = current_unix_now();
    int64_t now_mono = esp_timer_get_time();

    lock();
    market_snapshot_refresh_derived(&s_snap, wifi_ok, now_utc, now_mono);
    *out = s_snap;
    unlock();
}

void market_service_set_active_polling(bool active)
{
    if (!s_ready || s_queue == NULL) {
        return;
    }
    market_cmd_t cmd = active ? CMD_ENTER : CMD_LEAVE;
    (void)xQueueSend(s_queue, &cmd, 0);
}

void market_service_request_refresh(void)
{
    if (!s_ready || s_queue == NULL) {
        return;
    }
    market_cmd_t cmd = CMD_REFRESH;
    (void)xQueueSend(s_queue, &cmd, 0);
}

void market_service_on_wifi_connected(void)
{
    if (!s_ready || s_queue == NULL) {
        return;
    }
    market_cmd_t cmd = CMD_WIFI_CONNECTED;
    (void)xQueueSend(s_queue, &cmd, 0);
}
