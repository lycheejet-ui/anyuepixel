#pragma once

/*
 * 天气纯逻辑模块（JSON 解析、状态迁移、缓存过期判定、HTTP 结果分类）
 *
 * 与 FreeRTOS / ESP-IDF 解耦，便于直接纳入主机侧纯 C 单元测试。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "api_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEATHER_REFRESH_INTERVAL_SEC    (30 * 60)
#define WEATHER_STALE_AGE_SEC           (90 * 60)
#define WEATHER_VALID_EPOCH_MIN         1600000000LL
#define WEATHER_VALID_EPOCH_MAX         4102444800LL
#define WEATHER_MAX_BODY_BYTES          (8U * 1024U)

typedef enum {
    WEATHER_STATUS_UNCONFIGURED = 0, /*!< 后端地址未配置 */
    WEATHER_STATUS_LOADING,          /*!< 正在请求首个有效天气 */
    WEATHER_STATUS_OK,               /*!< 在线且缓存未过期 */
    WEATHER_STATUS_OFFLINE,          /*!< Wi-Fi 断开（保留已有缓存） */
    WEATHER_STATUS_STALE,            /*!< 缓存已过期或近期请求失败（保留已有缓存） */
    WEATHER_STATUS_ERROR,            /*!< 请求失败且尚无有效缓存 */
} weather_status_t;

/* 兼容规格文档状态命名 */
#define WEATHER_NOT_CONFIGURED WEATHER_STATUS_UNCONFIGURED
#define WEATHER_LOADING        WEATHER_STATUS_LOADING
#define WEATHER_READY          WEATHER_STATUS_OK
#define WEATHER_CACHED         WEATHER_STATUS_STALE
#define WEATHER_OFFLINE        WEATHER_STATUS_OFFLINE
#define WEATHER_ERROR          WEATHER_STATUS_ERROR

typedef enum {
    WEATHER_ERR_NONE = 0,
    WEATHER_ERR_UNCONFIGURED,
    WEATHER_ERR_OFFLINE,
    WEATHER_ERR_INVALID_CITY,
    WEATHER_ERR_HTTP_4XX,
    WEATHER_ERR_HTTP_5XX,
    WEATHER_ERR_TLS,
    WEATHER_ERR_NETWORK,
    WEATHER_ERR_PARSE,
} weather_err_t;

typedef enum {
    WEATHER_FETCH_OK = 0,
    WEATHER_FETCH_UNCONFIGURED,
    WEATHER_FETCH_OFFLINE,
    WEATHER_FETCH_INVALID_CITY,
    WEATHER_FETCH_HTTP_4XX,
    WEATHER_FETCH_HTTP_5XX,
    WEATHER_FETCH_TLS,
    WEATHER_FETCH_NETWORK,
    WEATHER_FETCH_PARSE,
} weather_fetch_outcome_t;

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
    weather_status_t status;
    weather_err_t last_err;
    int last_http_status;
    bool has_data;
    bool stale;
    bool offline;
    char city_id[API_CITY_MAX];
    api_weather_t data;
    int64_t fetched_at_unix;
    int64_t fetched_at_mono_us;
} weather_snapshot_t;

bool weather_city_id_is_valid(const char *city_id);

/**
 * @brief 解析 /v1/weather JSON 响应体并严格校验全部字段
 */
bool weather_parse_json(const char *body, size_t body_len, api_weather_t *out);

/**
 * @brief 根据数据时间戳与当前系统时间判定缓存是否过期
 */
bool weather_cache_is_stale(int64_t updated_at_unix, int64_t now_unix, int64_t max_age_sec);

/**
 * @brief 初始化天气状态快照
 */
void weather_snapshot_init(weather_snapshot_t *snap, const char *city_id, bool configured);

/**
 * @brief 将一次抓取结果应用到快照（出错时保留此前有效缓存并标记过期）
 */
void weather_snapshot_apply_fetch(weather_snapshot_t *snap,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  const api_weather_t *parsed_data,
                                  int64_t now_unix,
                                  int64_t now_mono_us);

/**
 * @brief 在读取快照时刷新实时派生状态（断网、过期超时）
 */
void weather_snapshot_refresh_derived(weather_snapshot_t *snap,
                                      bool wifi_connected,
                                      int64_t now_unix,
                                      int64_t now_mono_us);

/**
 * @brief 将 HTTP 传输结果与解析结果归类为统一拉取结果枚举
 */
weather_fetch_outcome_t weather_classify_http_result(int esp_err_val,
                                                     int http_status,
                                                     bool truncated,
                                                     bool tls_error,
                                                     bool parse_ok);

/**
 * @brief 根据连续失败次数计算指数退避秒数（30s -> 60s -> 120s -> 300s -> 600s）
 */
uint32_t weather_backoff_delay_sec(uint8_t consecutive_failures);

/**
 * @brief 根据 OpenWeatherMap / QWeather 图标代码映射 7 态天气视觉主题
 */
weather_theme_id_t weather_theme_from_icon(const char *icon);

#ifdef __cplusplus
}
#endif
