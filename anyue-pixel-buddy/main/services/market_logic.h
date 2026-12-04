#pragma once

/*
 * DataBull A 股行情纯 C 业务逻辑（无平台 / LVGL 依赖，可主机侧单元测试）
 *
 * - 解析 DataBull /cn/stock/tick JSON 响应（仅提取 lastPrice 与 lastClose，拒绝 {} 与非法数值）。
 * - 固件内使用双精度浮点计算涨跌额与涨跌幅，再格式化为 2 位小数展示。
 * - 严格按中国 A 股规则由 change_amount 正负决定颜色（红涨绿跌中性平盘）。
 * - 统一管理 12 种行情状态、前台 5 分钟刷新调度与并发去重，以及 NVS 缓存二进制编解码。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "databull_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MARKET_VALID_EPOCH_MIN         1600000000LL
#define MARKET_VALID_EPOCH_MAX         4102444800LL
#define MARKET_CST_OFFSET_SEC          (8LL * 3600LL)
#define MARKET_NVS_MAGIC               0x4D4B5444U /* 'MKTD' */

/* A 股红涨绿跌与状态点配色 */
#define MARKET_COLOR_RED               0xE86B6FU
#define MARKET_COLOR_GREEN             0x4DC496U
#define MARKET_COLOR_FLAT              0x9CA6B0U
#define MARKET_COLOR_DOT_LIVE          0x4EC89BU
#define MARKET_COLOR_DOT_AMBER         0xE6A94AU
#define MARKET_COLOR_DOT_ERR           0xE86B6FU
#define MARKET_COLOR_DOT_MUTED         0x7D8A88U

typedef enum {
    MARKET_DIR_DOWN = -1,
    MARKET_DIR_FLAT = 0,
    MARKET_DIR_UP = 1,
} market_direction_t;

typedef enum {
    MARKET_STATE_NOT_CONFIGURED = 0,
    MARKET_STATE_WAITING_FOR_WIFI,
    MARKET_STATE_CONNECTING,
    MARKET_STATE_FRESH,
    MARKET_STATE_CACHED,
    MARKET_STATE_STALE,
    MARKET_STATE_AUTH_ERROR,
    MARKET_STATE_PERMISSION_ERROR,
    MARKET_STATE_RATE_LIMITED,
    MARKET_STATE_DATA_UNAVAILABLE,
    MARKET_STATE_NETWORK_ERROR,
    MARKET_STATE_PARSE_ERROR,
} market_status_t;

typedef enum {
    MARKET_PARSE_OK = 0,
    MARKET_PARSE_EMPTY_OBJECT,
    MARKET_PARSE_ERROR,
} market_parse_result_t;

typedef enum {
    MARKET_FETCH_OK = 0,
    MARKET_FETCH_NOT_CONFIGURED,
    MARKET_FETCH_OFFLINE,
    MARKET_FETCH_AUTH_ERROR,
    MARKET_FETCH_PERMISSION_ERROR,
    MARKET_FETCH_RATE_LIMITED,
    MARKET_FETCH_DATA_UNAVAILABLE,
    MARKET_FETCH_NETWORK_ERROR,
    MARKET_FETCH_PARSE_ERROR,
} market_fetch_outcome_t;

typedef struct {
    char symbol[16];
    char tick_type[16];
    char display_name[40];
    double last_price;
    double last_close;
    double change_amount;
    double change_percent;
    int64_t fetch_timestamp;
} market_quote_t;

typedef struct {
    market_status_t state;
    bool wifi_connected;
    bool token_configured;
    bool has_data;
    bool from_cache;
    bool stale;
    int last_http_status;
    uint32_t retry_after_sec;
    market_quote_t quote;
    int64_t last_success_mono_us;
} market_snapshot_t;

typedef struct {
    bool token_configured;
    bool foreground_active;
    bool in_flight;
    bool has_cache;
    bool has_mono_fetch;
    int64_t last_success_mono_us;
    int64_t last_success_utc;
    int64_t backoff_until_mono_us;
    int64_t rate_limit_until_mono_us;
    uint8_t consecutive_transient_errors;
    bool auth_or_perm_latched;
} market_scheduler_t;

typedef struct {
    uint32_t magic;
    uint32_t cache_version;
    char symbol[16];
    char tick_type[16];
    char display_name[40];
    double last_price;
    double last_close;
    double change_amount;
    double change_percent;
    int64_t fetch_timestamp;
    uint32_t crc32;
} market_nvs_blob_t;

/* 供 settings_store.c 校验默认/持久化产品内部标识（如 SSE:000001） */
bool market_instrument_is_valid(const char *instrument);

/* JSON 解析与行情计算 */
market_parse_result_t market_parse_databull_tick_json(const char *body,
                                                      size_t body_len,
                                                      const char *symbol,
                                                      const char *tick_type,
                                                      const char *display_name,
                                                      int64_t fetch_timestamp_utc,
                                                      market_quote_t *out);

/* A 股涨跌方向与颜色（仅由 change_amount 正负决定） */
market_direction_t market_direction_from_change(double change_amount);
uint32_t market_cn_color_hex(double change_amount);

/* 2 位小数格式化与北京时间 HH:MM 格式化 */
bool market_format_price(double price, char *out, size_t out_cap);
bool market_format_change_amount(double change_amount, char *out, size_t out_cap);
bool market_format_change_percent(double change_percent, char *out, size_t out_cap);
bool market_format_delta_pair(double change_amount,
                              double change_percent,
                              char *out,
                              size_t out_cap);
bool market_format_fetch_hhmm_cst(int64_t fetch_utc, char *out, size_t out_cap);

/* HTTP 结果分类与快照状态机 */
market_fetch_outcome_t market_classify_http_result(int esp_err_val,
                                                   int http_status,
                                                   bool truncated,
                                                   bool tls_error,
                                                   market_parse_result_t parse_res);

void market_snapshot_init(market_snapshot_t *snap,
                          bool token_configured,
                          bool wifi_connected);

void market_snapshot_restore_cache(market_snapshot_t *snap,
                                   const market_quote_t *cached_quote);

void market_snapshot_set_connecting(market_snapshot_t *snap);

void market_snapshot_apply_fetch(market_snapshot_t *snap,
                                 market_fetch_outcome_t outcome,
                                 int http_status,
                                 uint32_t retry_after_sec,
                                 const market_quote_t *parsed_quote,
                                 int64_t now_mono_us);

void market_snapshot_refresh_derived(market_snapshot_t *snap,
                                     bool wifi_connected,
                                     int64_t now_utc,
                                     int64_t now_mono_us);

const char *market_state_badge_text(market_status_t state);
uint32_t market_state_dot_color(market_status_t state);

/* 5 分钟刷新调度与并发去重 */
void market_scheduler_init(market_scheduler_t *sched, bool token_configured);
void market_scheduler_seed_cache(market_scheduler_t *sched, int64_t fetch_timestamp_utc);
bool market_scheduler_cache_is_expired(const market_scheduler_t *sched,
                                       int64_t now_utc,
                                       int64_t now_mono_us);
bool market_scheduler_on_enter(market_scheduler_t *sched,
                               bool wifi_connected,
                               int64_t now_utc,
                               int64_t now_mono_us);
void market_scheduler_on_leave(market_scheduler_t *sched);
bool market_scheduler_on_tick(market_scheduler_t *sched,
                              bool wifi_connected,
                              int64_t now_utc,
                              int64_t now_mono_us);
bool market_scheduler_on_wifi_connected(market_scheduler_t *sched,
                                        int64_t now_utc,
                                        int64_t now_mono_us);
void market_scheduler_mark_started(market_scheduler_t *sched);
void market_scheduler_mark_finished(market_scheduler_t *sched,
                                    market_fetch_outcome_t outcome,
                                    uint32_t retry_after_sec,
                                    int64_t now_utc,
                                    int64_t now_mono_us);

/* NVS 缓存编解码 */
bool market_cache_encode(const market_quote_t *quote, market_nvs_blob_t *out_blob);
bool market_cache_decode(const market_nvs_blob_t *blob, market_quote_t *out_quote);

#ifdef __cplusplus
}
#endif
