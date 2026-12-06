/*
 * ShowAPI 天气预报国际版（3540-1）异步后台服务
 *
 * - 启动非阻塞恢复与当前选中城市匹配的 NVS 缓存，不匹配城市的数据绝不显示。
 * - 严格在后台任务执行 HTTPS TLS、GZIP 解压与 JSON 解析，绝不阻塞 LVGL UI 任务。
 * - 刷新策略：CST 08/12/16/20 定时（每设备 0~120s 错峰） + GOT_IP/启机 >4h + 显式切城。
 * - 进入天气页面绝不触发额外 HTTP 请求。
 */

#include "weather_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "settings_store.h"
#include "api_config.h"
#include "showapi_config.h"
#include "showapi_http.h"
#include "time_sync.h"
#include "wifi_manager.h"

static const char *TAG = "weather_svc";

static const char *api_cfg_weather_key(void)
{
    static char key[API_CFG_KEY_MAX];
    api_cfg_t cfg;
    api_config_get(API_SVC_WEATHER, &cfg);
    snprintf(key, sizeof(key), "%s", cfg.key);
    return key;
}

#define WEATHER_TASK_STACK          8192U
#define WEATHER_TASK_PRIO           4U
#define WEATHER_QUEUE_LEN           8U
#define WEATHER_LOOP_POLL_MS        (10U * 1000U)

#define SHOWAPI_NVS_NAMESPACE       "showapi_w"
#define SHOWAPI_NVS_KEY             "snap_v1"

typedef enum {
    CMD_STARTUP_CHECK = 0,
    CMD_WIFI_CONNECTED,
    CMD_TIME_VALID,
    CMD_SET_CITY,
} weather_cmd_type_t;

typedef struct {
    weather_cmd_type_t type;
    char city_id[32];
} weather_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static weather_snapshot_t s_snap;
static weather_scheduler_t s_sched;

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

static bool get_valid_utc(int64_t *out_utc)
{
    if (!time_sync_is_valid()) {
        if (out_utc != NULL) {
            *out_utc = 0;
        }
        return false;
    }
    int64_t now = (int64_t)time(NULL);
    if (now < WEATHER_VALID_EPOCH_MIN) {
        if (out_utc != NULL) {
            *out_utc = 0;
        }
        return false;
    }
    if (out_utc != NULL) {
        *out_utc = now;
    }
    return true;
}

static bool is_wifi_connected_now(void)
{
    if (!wifi_manager_is_ready()) {
        return false;
    }
    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    return wifi.connected;
}

static bool load_city_cache_from_nvs(const char *expected_city_id,
                                     showapi_weather_data_t *out_data,
                                     int64_t *out_fetch_utc,
                                     char *out_slot,
                                     size_t out_slot_cap)
{
    bool loaded = false;
    nvs_handle_t h = 0;
    if (nvs_open(SHOWAPI_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }

    size_t len = 0U;
    if (nvs_get_blob(h, SHOWAPI_NVS_KEY, NULL, &len) == ESP_OK &&
        len == sizeof(showapi_nvs_blob_t)) {
        showapi_nvs_blob_t *blob = (showapi_nvs_blob_t *)malloc(sizeof(showapi_nvs_blob_t));
        if (blob != NULL) {
            if (nvs_get_blob(h, SHOWAPI_NVS_KEY, blob, &len) == ESP_OK &&
                showapi_nvs_decode(blob, len, expected_city_id, out_data,
                                   out_fetch_utc, out_slot, out_slot_cap)) {
                loaded = true;
            }
            free(blob);
        }
    }
    nvs_close(h);
    return loaded;
}

static void save_cache_to_nvs(const showapi_weather_data_t *data,
                              int64_t last_successful_fetch_utc,
                              const char *last_attempted_slot)
{
    showapi_nvs_blob_t *blob = (showapi_nvs_blob_t *)malloc(sizeof(showapi_nvs_blob_t));
    if (blob == NULL) {
        ESP_LOGW(TAG, "NVS 持久化失败：内存不足");
        return;
    }

    if (!showapi_nvs_encode(data, last_successful_fetch_utc, last_attempted_slot, blob)) {
        free(blob);
        return;
    }

    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(SHOWAPI_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, SHOWAPI_NVS_KEY, blob, sizeof(showapi_nvs_blob_t));
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "写入天气 NVS 缓存失败: %s", esp_err_to_name(err));
    }
    free(blob);
}

static void execute_weather_fetch(weather_trigger_kind_t trig, const char *slot_or_null)
{
    int64_t now_utc = 0;
    (void)get_valid_utc(&now_utc);
    int64_t now_mono = esp_timer_get_time();

    if (!showapi_app_key_is_valid(api_cfg_weather_key())) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, NULL, WEATHER_FETCH_UNCONFIGURED, 0, NULL, now_utc, now_mono);
        unlock();
        return;
    }

    char city_id[32] = {0};
    lock();
    snprintf(city_id, sizeof(city_id), "%s", s_sched.current_city_id);
    unlock();

    const weather_city_info_t *city = weather_city_find_by_id(city_id);
    if (city == NULL) {
        city = weather_city_default();
        snprintf(city_id, sizeof(city_id), "%s", city->id);
    }

    if (!is_wifi_connected_now()) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, city_id, WEATHER_FETCH_OFFLINE, 0, NULL, now_utc, now_mono);
        unlock();
        return;
    }

    char *json_buf = (char *)heap_caps_malloc(SHOWAPI_MAX_JSON_BYTES + 1U,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (json_buf == NULL) {
        json_buf = (char *)malloc(SHOWAPI_MAX_JSON_BYTES + 1U);
    }
    if (json_buf == NULL) {
        lock();
        weather_snapshot_apply_fetch(&s_snap, city_id, WEATHER_FETCH_NETWORK, 0, NULL, now_utc, now_mono);
        unlock();
        ESP_LOGE(TAG, "分配 ShowAPI JSON 缓冲失败");
        return;
    }

    lock();
    weather_sched_begin_request(&s_sched, slot_or_null, now_mono);
    weather_snapshot_set_connecting(&s_snap, true);
    unlock();

    char redacted_url[SHOWAPI_URL_MAX_LEN] = {0};
    (void)showapi_http_build_redacted_url(city->lon, city->lat, redacted_url, sizeof(redacted_url));
    ESP_LOGI(TAG, "发起 ShowAPI 请求 (trigger=%d, city=%s): POST %s",
             (int)trig, city->name_zh, redacted_url);

    showapi_http_result_t http_res = {0};
    size_t json_len = 0U;
    esp_err_t err = showapi_http_fetch_current(api_cfg_weather_key(),
                                               city->lon,
                                               city->lat,
                                               json_buf,
                                               SHOWAPI_MAX_JSON_BYTES + 1U,
                                               &json_len,
                                               &http_res);

    showapi_weather_data_t parsed = {0};
    showapi_parse_result_t parse_res = SHOWAPI_PARSE_INVALID_JSON;
    int res_code = -1;
    int ret_code = -1;

    if (err == ESP_OK && !http_res.truncated && !http_res.gzip_error &&
        http_res.http_status >= 200 && http_res.http_status < 300 && json_len > 0U) {
        parse_res = showapi_parse_current_json(json_buf, json_len, city->id,
                                               &parsed, &res_code, &ret_code);
    }

    free(json_buf);
    json_buf = NULL;

    weather_fetch_outcome_t outcome = weather_classify_http_result(
        (int)err, http_res.http_status, http_res.truncated,
        http_res.tls_error, http_res.gzip_error, parse_res);

    int64_t done_utc = 0;
    (void)get_valid_utc(&done_utc);
    int64_t done_mono = esp_timer_get_time();

    char slot_copy[16] = {0};
    bool should_persist = false;

    lock();
    weather_sched_finish_request(&s_sched, city->id, outcome, http_res.http_status,
                                 http_res.retry_after_sec, done_utc, done_mono);
    weather_snapshot_apply_fetch(&s_snap, city->id, outcome, http_res.http_status,
                                 (outcome == WEATHER_FETCH_OK) ? &parsed : NULL,
                                 done_utc, done_mono);
    if (outcome == WEATHER_FETCH_OK && strcmp(s_snap.selected_city_id, city->id) == 0) {
        snprintf(slot_copy, sizeof(slot_copy), "%s", s_sched.last_attempted_slot);
        should_persist = true;
    }
    unlock();

    if (outcome == WEATHER_FETCH_OK) {
        if (should_persist) {
            save_cache_to_nvs(&parsed, done_utc, slot_copy);
        }
        ESP_LOGI(TAG, "ShowAPI 天气已更新：city=%s, %s %d°C, 湿度=%u%%, PM2.5=%d",
                 city->name_zh, parsed.weather_text, (int)parsed.temp_c_display,
                 (unsigned)parsed.humidity_pct, parsed.has_pm25 ? (int)parsed.pm25_display : -1);
    } else {
        ESP_LOGW(TAG, "ShowAPI 天气拉取失败：city=%s, http=%d, res=%d, ret=%d, outcome=%d（保留已有缓存）",
                 city->name_zh, http_res.http_status, res_code, ret_code, (int)outcome);
    }
}

static void weather_worker(void *arg)
{
    (void)arg;
    weather_cmd_t cmd;

    for (;;) {
        BaseType_t got = xQueueReceive(s_queue, &cmd, pdMS_TO_TICKS(WEATHER_LOOP_POLL_MS));
        bool configured = showapi_app_key_is_valid(api_cfg_weather_key());
        bool wifi_ok = is_wifi_connected_now();
        int64_t now_utc = 0;
        bool time_ok = get_valid_utc(&now_utc);
        int64_t now_mono = esp_timer_get_time();

        weather_trigger_kind_t trig = WEATHER_TRIG_NONE;
        char slot[16] = {0};

        lock();
        if (got == pdTRUE) {
            if (cmd.type == CMD_SET_CITY) {
                trig = weather_sched_on_city_change(&s_sched, cmd.city_id,
                                                    configured, wifi_ok, now_mono);
            } else if (cmd.type == CMD_STARTUP_CHECK) {
                trig = weather_sched_on_reconnect(&s_sched, configured, wifi_ok, time_ok,
                                                  now_utc, now_mono, true, true);
            } else if (cmd.type == CMD_WIFI_CONNECTED) {
                trig = weather_sched_on_reconnect(&s_sched, configured, wifi_ok, time_ok,
                                                  now_utc, now_mono, false, true);
            } else if (cmd.type == CMD_TIME_VALID) {
                if (weather_sched_get_city_last_success(&s_sched, s_sched.current_city_id) < WEATHER_VALID_EPOCH_MIN) {
                    trig = weather_sched_on_reconnect(&s_sched, configured, wifi_ok, time_ok,
                                                      now_utc, now_mono, false, true);
                }
            }
        }
        if (trig == WEATHER_TRIG_NONE) {
            trig = weather_sched_eval_tick(&s_sched, configured, wifi_ok, time_ok,
                                           now_utc, now_mono, slot, sizeof(slot));
        }
        unlock();

        if (trig != WEATHER_TRIG_NONE) {
            execute_weather_fetch(trig, (slot[0] != '\0') ? slot : NULL);
        }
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
    const weather_city_info_t *city = weather_city_find_by_id(settings.weather_city_id);
    if (city == NULL) {
        city = weather_city_default();
        (void)settings_store_save_city_id(city->id);
    }

    uint8_t mac[6] = {0};
    (void)esp_efuse_mac_get_default(mac);
    uint32_t stagger_sec = weather_compute_stagger_sec(mac);
    memset(mac, 0, sizeof(mac));

    bool configured = showapi_app_key_is_valid(api_cfg_weather_key());
    weather_snapshot_init(&s_snap, city->id, configured);

    showapi_weather_data_t restored = {0};
    int64_t restored_utc = 0;
    char restored_slot[16] = {0};
    bool has_nvs = load_city_cache_from_nvs(city->id, &restored, &restored_utc,
                                            restored_slot, sizeof(restored_slot));

    weather_sched_init(&s_sched, city->id, stagger_sec,
                       has_nvs ? restored_utc : 0,
                       restored_slot);
    if (has_nvs) {
        weather_snapshot_restore_cached(&s_snap, &restored, restored_utc);
        ESP_LOGI(TAG, "已恢复 NVS 天气缓存：city=%s, %s %d°C",
                 city->name_zh, restored.weather_text, (int)restored.temp_c_display);
    }

    if (xTaskCreate(weather_worker, "weather_svc", WEATHER_TASK_STACK, NULL, WEATHER_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "创建天气后台任务失败");
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "ShowAPI 天气直连服务已启动：configured=%d, city=%s, 错峰=%u s",
             configured ? 1 : 0, city->name_zh, (unsigned)stagger_sec);

    if (is_wifi_connected_now()) {
        weather_cmd_t cmd = { .type = CMD_STARTUP_CHECK };
        (void)xQueueSend(s_queue, &cmd, 0);
    }

    return ESP_OK;
}

void weather_service_get_snapshot(weather_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }

    bool wifi_ok = is_wifi_connected_now();
    int64_t now_utc = 0;
    bool time_ok = get_valid_utc(&now_utc);
    int64_t now_mono = esp_timer_get_time();

    lock();
    weather_snapshot_refresh_derived(&s_snap, wifi_ok, time_ok, now_utc, now_mono);
    *out = s_snap;
    unlock();
}

void weather_service_on_wifi_connected(void)
{
    if (!s_ready || s_queue == NULL) {
        return;
    }
    weather_cmd_t cmd = { .type = CMD_WIFI_CONNECTED };
    (void)xQueueSend(s_queue, &cmd, 0);
}

void weather_service_on_time_valid(void)
{
    if (!s_ready || s_queue == NULL) {
        return;
    }
    weather_cmd_t cmd = { .type = CMD_TIME_VALID };
    (void)xQueueSend(s_queue, &cmd, 0);
}

void weather_service_request_refresh_if_stale(void)
{
    /* 规格要求：打开天气页面绝不触发额外 HTTP 请求 */
}

esp_err_t weather_service_set_city(const char *city_id)
{
    const weather_city_info_t *city = weather_city_find_by_id(city_id);
    if (city == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = settings_store_save_city_id(city->id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "持久化城市失败: %s", esp_err_to_name(err));
    }

    if (!s_ready || s_queue == NULL) {
        return err;
    }

    showapi_weather_data_t cached = {0};
    int64_t cached_utc = 0;
    bool has_cached = load_city_cache_from_nvs(city->id, &cached, &cached_utc, NULL, 0U);

    lock();
    (void)weather_snapshot_switch_city(&s_snap, city->id, has_cached ? &cached : NULL, cached_utc);
    unlock();

    weather_cmd_t cmd = {
        .type = CMD_SET_CITY,
    };
    snprintf(cmd.city_id, sizeof(cmd.city_id), "%s", city->id);
    return (xQueueSend(s_queue, &cmd, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}
