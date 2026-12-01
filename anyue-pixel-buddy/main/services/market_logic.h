#pragma once

/*
 * 股票行情纯 C 业务逻辑（无平台 / LVGL 依赖，可主机侧单元测试）
 *
 * - 解析与严格校验 /v1/market/quote 与 /v1/market/lookup JSON 响应。
 * - 统一管理行情状态快照（OK / LOADING / OFFLINE / STALE / ERROR / UNCONFIGURED）。
 * - 实现 A/港股（红涨绿跌）与美股（绿涨红跌）市场色彩区分与定点整数格式化。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "api_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MARKET_DEFAULT_INSTRUMENT      "SSE:000001"
#define MARKET_MAX_BODY_BYTES          (8U * 1024U)
#define MARKET_REFRESH_OPEN_SEC        15
#define MARKET_REFRESH_CLOSED_SEC      120
#define MARKET_STALE_AGE_SEC           300
#define MARKET_VALID_EPOCH_MIN         1600000000LL
#define MARKET_VALID_EPOCH_MAX         4102444800LL
#define MARKET_LOOKUP_MAX_CANDIDATES   4U

#define MARKET_COLOR_RED               0xE86B6FU
#define MARKET_COLOR_GREEN             0x4DC496U
#define MARKET_COLOR_FLAT              0x9CA6B0U
#define MARKET_COLOR_DOT_LIVE          0x4EC89BU
#define MARKET_COLOR_DOT_AMBER         0xE6A94AU
#define MARKET_COLOR_DOT_MUTED         0x7D8A88U

typedef enum {
    MARKET_SCHEME_CN_HK = 0, /*!< A 股 / 港股：红涨绿跌 */
    MARKET_SCHEME_US,        /*!< 美股：绿涨红跌 */
} market_color_scheme_t;

typedef enum {
    MARKET_DIR_DOWN = -1,
    MARKET_DIR_FLAT = 0,
    MARKET_DIR_UP = 1,
} market_direction_t;

typedef enum {
    MARKET_STATUS_UNCONFIGURED = 0,
    MARKET_STATUS_LOADING,
    MARKET_STATUS_OK,
    MARKET_STATUS_OFFLINE,
    MARKET_STATUS_STALE,
    MARKET_STATUS_ERROR,
} market_status_t;

typedef enum {
    MARKET_FETCH_OK = 0,
    MARKET_FETCH_UNCONFIGURED,
    MARKET_FETCH_OFFLINE,
    MARKET_FETCH_INVALID_INSTRUMENT,
    MARKET_FETCH_HTTP_4XX,
    MARKET_FETCH_HTTP_5XX,
    MARKET_FETCH_TLS,
    MARKET_FETCH_NETWORK,
    MARKET_FETCH_PARSE,
} market_fetch_outcome_t;

typedef enum {
    MARKET_BADGE_LIVE = 0,
    MARKET_BADGE_DELAYED,
    MARKET_BADGE_CLOSED,
    MARKET_BADGE_CACHED,
    MARKET_BADGE_OFFLINE,
    MARKET_BADGE_UNCONFIGURED,
    MARKET_BADGE_LOADING,
    MARKET_BADGE_ERROR,
} market_badge_t;

typedef enum {
    MARKET_LOOKUP_IDLE = 0,
    MARKET_LOOKUP_BUSY,
    MARKET_LOOKUP_AMBIGUOUS,
    MARKET_LOOKUP_NOT_FOUND,
    MARKET_LOOKUP_ERROR,
} market_lookup_state_t;

typedef struct {
    bool ambiguous;
    api_instrument_t single;
    api_instrument_t candidates[MARKET_LOOKUP_MAX_CANDIDATES];
    uint8_t candidate_count;
} market_lookup_result_t;

typedef struct {
    market_status_t status;
    int last_http_status;
    bool has_data;
    bool stale;
    bool offline;
    char instrument[API_INSTRUMENT_MAX];
    api_quote_t data;
    int64_t fetched_at_unix;
    int64_t fetched_at_mono_us;

    market_lookup_state_t lookup_state;
    api_instrument_t lookup_candidates[MARKET_LOOKUP_MAX_CANDIDATES];
    uint8_t lookup_candidate_count;
    char lookup_msg[48];
} market_snapshot_t;

bool market_instrument_is_valid(const char *instrument);
bool market_code_is_valid(const char *code);
const char *market_extract_symbol(const char *instrument);

market_color_scheme_t market_color_scheme_for(const char *instrument);
market_direction_t market_quote_direction(const api_quote_t *quote);
uint32_t market_delta_color_hex(const char *instrument, market_direction_t dir);

bool market_format_price(api_milli_t last_milli, char *out, size_t out_size);
bool market_format_delta(api_milli_t change_milli, int16_t change_pct_bp, char *out, size_t out_size);

bool market_parse_quote_json(const char *body, size_t body_len, api_quote_t *out);
bool market_parse_lookup_json(const char *body, size_t body_len, market_lookup_result_t *out);

void market_snapshot_init(market_snapshot_t *snap, const char *instrument, bool configured);
void market_snapshot_apply_fetch(market_snapshot_t *snap,
                                 market_fetch_outcome_t outcome,
                                 int http_status,
                                 const api_quote_t *parsed_data,
                                 int64_t now_unix,
                                 int64_t now_mono_us);
void market_snapshot_refresh_derived(market_snapshot_t *snap,
                                     bool wifi_connected,
                                     int64_t now_unix,
                                     int64_t now_mono_us);

market_fetch_outcome_t market_classify_http_result(int esp_err_val,
                                                   int http_status,
                                                   bool truncated,
                                                   bool tls_error,
                                                   bool parse_ok);

market_badge_t market_derive_badge(const market_snapshot_t *snap);
const char *market_badge_text(market_badge_t badge);
uint32_t market_badge_color_hex(market_badge_t badge);

#ifdef __cplusplus
}
#endif
