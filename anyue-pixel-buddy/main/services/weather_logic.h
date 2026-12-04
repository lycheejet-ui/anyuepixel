#pragma once

/*
 * ShowAPI 天气预报国际版（3540-1）纯 C 业务逻辑模块
 *
 * 与 FreeRTOS / ESP-IDF 解耦，直接纳入主机侧纯 C 单元测试：
 *  - ShowAPI 外层信封 + showapi_res_body 严格解析与 PM2.5 缺失容错
 *  - 可选 GZIP 响应解压防护
 *  - 每设备 0~120s 错峰 + Asia/Shanghai 08:00/12:00/16:00/20:00 定时 + GOT_IP > 4h + 切城防重调度
 *  - 绑定 city_id 的 NVS 快照编解码（含 Schema 版本号与 CRC32）
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHOWAPI_MAX_RAW_BYTES             (16U * 1024U)
#define SHOWAPI_MAX_JSON_BYTES            (16U * 1024U)
#define WEATHER_VALID_EPOCH_MIN           1600000000LL
#define WEATHER_VALID_EPOCH_MAX           4102444800LL
#define WEATHER_STALE_AGE_SEC             (60LL * 60LL)          /* 超过 1 小时标为过期 */
#define WEATHER_RECONNECT_THRESHOLD_SEC   (4LL * 60LL * 60LL)    /* 严格大于 4 小时才重连刷新 */
#define WEATHER_STAGGER_MAX_SEC           120U                   /* 单设备错峰 0~120 秒 */
#define WEATHER_COALESCE_WINDOW_US        (5LL * 1000000LL)      /* 5 秒防抖合并窗口 */
#define WEATHER_MAX_TRANSIENT_RETRIES     3U
#define WEATHER_CITY_HISTORY_MAX          8U
#define SHOWAPI_CACHE_SCHEMA_VERSION      2U

typedef enum {
    WEATHER_STATE_NOT_CONFIGURED = 0,
    WEATHER_STATE_CONNECTING,
    WEATHER_STATE_FRESH,
    WEATHER_STATE_STALE,
    WEATHER_STATE_OFFLINE_CACHED,
    WEATHER_STATE_OFFLINE_NO_DATA,
    WEATHER_STATE_ERROR,
} weather_status_t;

typedef enum {
    WEATHER_ERR_NONE = 0,
    WEATHER_ERR_UNCONFIGURED,
    WEATHER_ERR_OFFLINE,
    WEATHER_ERR_HTTP_4XX,
    WEATHER_ERR_HTTP_429,
    WEATHER_ERR_HTTP_5XX,
    WEATHER_ERR_QUOTA,
    WEATHER_ERR_API_CODE,
    WEATHER_ERR_TLS,
    WEATHER_ERR_NETWORK,
    WEATHER_ERR_GZIP,
    WEATHER_ERR_PARSE,
} weather_err_t;

typedef enum {
    WEATHER_FETCH_OK = 0,
    WEATHER_FETCH_UNCONFIGURED,
    WEATHER_FETCH_OFFLINE,
    WEATHER_FETCH_HTTP_429,
    WEATHER_FETCH_HTTP_4XX,
    WEATHER_FETCH_HTTP_5XX,
    WEATHER_FETCH_QUOTA,
    WEATHER_FETCH_API_CODE,
    WEATHER_FETCH_TLS,
    WEATHER_FETCH_NETWORK,
    WEATHER_FETCH_GZIP,
    WEATHER_FETCH_PARSE,
} weather_fetch_outcome_t;

typedef enum {
    SHOWAPI_PARSE_OK = 0,
    SHOWAPI_PARSE_INVALID_JSON,
    SHOWAPI_PARSE_API_ERROR,
    SHOWAPI_PARSE_QUOTA_ERROR,
    SHOWAPI_PARSE_INVALID_PAYLOAD,
} showapi_parse_result_t;

typedef enum {
    WEATHER_THEME_SUNNY = 0,
    WEATHER_THEME_CLOUDY,
    WEATHER_THEME_OVERCAST,
    WEATHER_THEME_RAINY,
    WEATHER_THEME_THUNDER,
    WEATHER_THEME_SNOWY,
    WEATHER_THEME_NIGHT,
    WEATHER_THEME_COUNT
} weather_theme_id_t;

typedef struct {
    char city_id[32];
    char weather_text[48];
    double temp_c_raw;
    int16_t temp_c_display;
    uint8_t humidity_pct;
    bool has_pm25;
    double pm25_raw;              /*!< 仅原始 now.air_quality.pm2_5；缺失时为 -1.0 */
    int16_t pm25_display;         /*!< lround(pm25_raw)；缺失时为 -1，绝不推算等级 */
    char provider_city[48];
    char provider_region[48];
    char provider_country[48];
    char provider_localtime[32];
    double provider_lat;
    double provider_lon;
    bool has_provider_coords;
} showapi_weather_data_t;

typedef struct {
    weather_status_t status;
    weather_err_t last_err;
    int last_http_status;
    bool configured;
    bool wifi_connected;
    bool time_valid;
    bool connecting;
    bool has_data;
    bool stale;
    bool offline;
    char selected_city_id[32];
    showapi_weather_data_t data;
    int64_t last_successful_fetch_utc;
    int64_t last_successful_fetch_mono_us;
} weather_snapshot_t;

typedef enum {
    WEATHER_TRIG_NONE = 0,
    WEATHER_TRIG_SCHEDULED_SLOT,
    WEATHER_TRIG_RECONNECT,
    WEATHER_TRIG_STARTUP,
    WEATHER_TRIG_CITY_CHANGE,
    WEATHER_TRIG_RETRY,
} weather_trigger_kind_t;

typedef struct {
    char city_id[32];
    int64_t last_successful_fetch_utc;
} weather_city_timestamp_t;

typedef struct {
    char current_city_id[32];
    uint32_t stagger_sec;
    bool in_flight;
    bool pending_city_refresh;
    bool pending_staggered_reconnect;
    int64_t reconnect_ready_mono_us;
    char last_attempted_slot[16];     /* YYYYMMDD-HH (CST) */
    int64_t last_fetch_start_mono_us;
    int64_t retry_not_before_mono_us;
    uint8_t consecutive_failures;
    weather_city_timestamp_t city_history[WEATHER_CITY_HISTORY_MAX];
} weather_scheduler_t;

typedef struct {
    uint32_t magic;
    uint16_t schema_version;
    uint16_t reserved;
    char city_id[32];
    int64_t last_successful_fetch_utc;
    char last_attempted_slot[16];
    showapi_weather_data_t data;
    uint32_t crc32;
} showapi_nvs_blob_t;

/* ---- 基础校验、解析与格式化 ---- */

bool weather_city_id_is_valid(const char *city_id);

showapi_parse_result_t showapi_parse_current_json(const char *body,
                                                  size_t body_len,
                                                  const char *city_id,
                                                  showapi_weather_data_t *out,
                                                  int *out_res_code,
                                                  int *out_ret_code);

bool showapi_validate_data(const showapi_weather_data_t *data, const char *expected_city_id);

bool weather_format_hhmm_cst(int64_t utc_epoch, char *buf, size_t cap);

uint32_t weather_compute_stagger_sec(const uint8_t mac[6]);

/* ---- GZIP 辅助 ---- */

bool showapi_bytes_look_like_gzip(const uint8_t *buf, size_t len);
bool showapi_decompress_gzip(const uint8_t *in, size_t in_len,
                             char *out_json, size_t out_cap, size_t *out_len);

/* ---- 结果归类 ---- */

weather_fetch_outcome_t weather_classify_http_result(int esp_err_val,
                                                     int http_status,
                                                     bool truncated,
                                                     bool tls_error,
                                                     bool gzip_error,
                                                     showapi_parse_result_t parse_res);

/* ---- 统一调度、错峰与去重状态机 ---- */

void weather_sched_init(weather_scheduler_t *sched,
                        const char *initial_city_id,
                        uint32_t stagger_sec,
                        int64_t restored_fetch_utc,
                        const char *restored_slot);

bool weather_sched_active_slot_cst(int64_t utc_epoch,
                                   uint32_t stagger_sec,
                                   char *out_slot,
                                   size_t cap);

int64_t weather_sched_get_city_last_success(const weather_scheduler_t *sched, const char *city_id);

weather_trigger_kind_t weather_sched_on_reconnect(weather_scheduler_t *sched,
                                                  bool configured,
                                                  bool wifi_connected,
                                                  bool time_valid,
                                                  int64_t utc_now,
                                                  int64_t mono_now_us,
                                                  bool is_startup,
                                                  bool apply_stagger);

weather_trigger_kind_t weather_sched_on_city_change(weather_scheduler_t *sched,
                                                    const char *new_city_id,
                                                    bool configured,
                                                    bool wifi_connected,
                                                    int64_t mono_now_us);

weather_trigger_kind_t weather_sched_eval_tick(weather_scheduler_t *sched,
                                               bool configured,
                                               bool wifi_connected,
                                               bool time_valid,
                                               int64_t utc_now,
                                               int64_t mono_now_us,
                                               char *out_slot,
                                               size_t slot_cap);

void weather_sched_begin_request(weather_scheduler_t *sched,
                                 const char *slot_or_null,
                                 int64_t mono_now_us);

void weather_sched_finish_request(weather_scheduler_t *sched,
                                  const char *fetched_city_id,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  uint32_t retry_after_sec,
                                  int64_t utc_now,
                                  int64_t mono_now_us);

uint32_t weather_backoff_delay_sec(uint8_t consecutive_failures);

/* ---- NVS 持久化编解码 ---- */

bool showapi_nvs_encode(const showapi_weather_data_t *data,
                        int64_t last_successful_fetch_utc,
                        const char *last_attempted_slot,
                        showapi_nvs_blob_t *out_blob);

bool showapi_nvs_decode(const showapi_nvs_blob_t *blob,
                        size_t blob_len,
                        const char *expected_city_id,
                        showapi_weather_data_t *out_data,
                        int64_t *out_fetch_utc,
                        char *out_slot,
                        size_t out_slot_cap);

/* ---- 天气快照状态机与主题映射 ---- */

void weather_snapshot_init(weather_snapshot_t *snap, const char *city_id, bool configured);

bool weather_snapshot_switch_city(weather_snapshot_t *snap,
                                  const char *new_city_id,
                                  const showapi_weather_data_t *cached_or_null,
                                  int64_t cached_fetch_utc);

void weather_snapshot_restore_cached(weather_snapshot_t *snap,
                                     const showapi_weather_data_t *data,
                                     int64_t last_successful_fetch_utc);

void weather_snapshot_set_connecting(weather_snapshot_t *snap, bool connecting);

void weather_snapshot_apply_fetch(weather_snapshot_t *snap,
                                  const char *requested_city_id,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  const showapi_weather_data_t *parsed_data,
                                  int64_t now_utc,
                                  int64_t now_mono_us);

void weather_snapshot_refresh_derived(weather_snapshot_t *snap,
                                      bool wifi_connected,
                                      bool time_valid,
                                      int64_t now_utc,
                                      int64_t now_mono_us);

weather_theme_id_t weather_theme_from_description(const char *weather_text);
weather_theme_id_t weather_theme_from_icon(const char *icon);

#ifdef __cplusplus
}
#endif
