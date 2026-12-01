/*
 * 股票行情纯 C 业务逻辑实现
 */

#include "market_logic.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "json_util.h"

#define MARKET_MILLI_MAX    1000000000LL
#define MARKET_MILLI_MIN   (-1000000000LL)
#define MARKET_PCT_BP_MAX   50000LL
#define MARKET_PCT_BP_MIN  (-50000LL)

static int64_t abs_i64(int64_t v)
{
    return (v < 0) ? -v : v;
}

bool market_instrument_is_valid(const char *instrument)
{
    if (instrument == NULL) {
        return false;
    }
    size_t len = strnlen(instrument, API_INSTRUMENT_MAX);
    if (len == 0U || len >= API_INSTRUMENT_MAX) {
        return false;
    }

    const char *colon = strchr(instrument, ':');
    if (colon == NULL) {
        return false;
    }

    size_t ex_len = (size_t)(colon - instrument);
    size_t sym_len = len - ex_len - 1U;
    if (ex_len < 2U || ex_len > 8U || sym_len < 1U || sym_len > 10U) {
        return false;
    }

    for (size_t i = 0; i < ex_len; i++) {
        char c = instrument[i];
        if (c < 'A' || c > 'Z') {
            return false;
        }
    }
    for (size_t i = 0; i < sym_len; i++) {
        char c = colon[1U + i];
        bool ok = (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') ||
                  (c == '.') || (c == '-');
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool market_code_is_valid(const char *code)
{
    if (code == NULL) {
        return false;
    }
    size_t len = strnlen(code, API_INSTRUMENT_MAX);
    if (len < 1U || len > 10U) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char c = code[i];
        bool ok = (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') ||
                  (c == '.') || (c == '-');
        if (!ok) {
            return false;
        }
    }
    return true;
}

const char *market_extract_symbol(const char *instrument)
{
    if (instrument == NULL) {
        return "";
    }
    const char *colon = strchr(instrument, ':');
    return (colon != NULL && colon[1] != '\0') ? (colon + 1) : instrument;
}

market_color_scheme_t market_color_scheme_for(const char *instrument)
{
    if (instrument == NULL) {
        return MARKET_SCHEME_CN_HK;
    }
    if (strncmp(instrument, "NASDAQ:", 7) == 0 ||
        strncmp(instrument, "NYSE:", 5) == 0 ||
        strncmp(instrument, "AMEX:", 5) == 0 ||
        strncmp(instrument, "US:", 3) == 0) {
        return MARKET_SCHEME_US;
    }
    return MARKET_SCHEME_CN_HK;
}

market_direction_t market_quote_direction(const api_quote_t *quote)
{
    if (quote == NULL) {
        return MARKET_DIR_FLAT;
    }
    /* 四舍五入到 0.01 后再判断正负/平盘，避免显示 +0.00 */
    int64_t cents = (quote->change >= 0)
                        ? ((int64_t)quote->change + 5LL) / 10LL
                        : -((-(int64_t)quote->change + 5LL) / 10LL);
    if (cents > 0) {
        return MARKET_DIR_UP;
    }
    if (cents < 0) {
        return MARKET_DIR_DOWN;
    }
    return MARKET_DIR_FLAT;
}

uint32_t market_delta_color_hex(const char *instrument, market_direction_t dir)
{
    if (dir == MARKET_DIR_FLAT) {
        return MARKET_COLOR_FLAT;
    }
    market_color_scheme_t scheme = market_color_scheme_for(instrument);
    if (scheme == MARKET_SCHEME_US) {
        return (dir == MARKET_DIR_UP) ? MARKET_COLOR_GREEN : MARKET_COLOR_RED;
    }
    return (dir == MARKET_DIR_UP) ? MARKET_COLOR_RED : MARKET_COLOR_GREEN;
}

bool market_format_price(api_milli_t last_milli, char *out, size_t out_size)
{
    if (out == NULL || out_size < 6U || last_milli < 0) {
        return false;
    }
    int64_t cents = ((int64_t)last_milli + 5LL) / 10LL;
    int64_t whole = cents / 100LL;
    int64_t frac = cents % 100LL;
    int written = snprintf(out, out_size, "%lld.%02lld", (long long)whole, (long long)frac);
    return written > 0 && (size_t)written < out_size;
}

bool market_format_delta(api_milli_t change_milli, int16_t change_pct_bp, char *out, size_t out_size)
{
    if (out == NULL || out_size < 16U) {
        return false;
    }

    int64_t abs_cents = (abs_i64(change_milli) + 5LL) / 10LL;
    int64_t abs_bp = abs_i64(change_pct_bp);

    char sign_ch = '\0';
    if (abs_cents > 0 || abs_bp > 0) {
        if (change_milli > 0 || (change_milli == 0 && change_pct_bp > 0)) {
            sign_ch = '+';
        } else if (change_milli < 0 || change_pct_bp < 0) {
            sign_ch = '-';
        }
    }

    int64_t ch_whole = abs_cents / 100LL;
    int64_t ch_frac = abs_cents % 100LL;
    int64_t bp_whole = abs_bp / 100LL;
    int64_t bp_frac = abs_bp % 100LL;

    int written = 0;
    if (sign_ch == '\0') {
        written = snprintf(out, out_size, "%lld.%02lld (%lld.%02lld%%)",
                           (long long)ch_whole, (long long)ch_frac,
                           (long long)bp_whole, (long long)bp_frac);
    } else {
        written = snprintf(out, out_size, "%c%lld.%02lld (%c%lld.%02lld%%)",
                           sign_ch, (long long)ch_whole, (long long)ch_frac,
                           sign_ch, (long long)bp_whole, (long long)bp_frac);
    }
    return written > 0 && (size_t)written < out_size;
}

bool market_parse_quote_json(const char *body, size_t body_len, api_quote_t *out)
{
    if (out == NULL) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, MARKET_MAX_BODY_BYTES);
    if (root == NULL) {
        return false;
    }

    api_quote_t parsed = {0};
    int64_t last_val = 0;
    int64_t change_val = 0;
    int64_t pct_bp_val = 0;
    int64_t quote_at = 0;
    bool market_open = false;
    bool delayed = false;

    bool ok = json_util_get_string(root, "instrument", parsed.instrument, sizeof(parsed.instrument), false) &&
              market_instrument_is_valid(parsed.instrument) &&
              json_util_get_string(root, "name", parsed.name, sizeof(parsed.name), false) &&
              json_util_get_int64(root, "last", 0, MARKET_MILLI_MAX, &last_val) &&
              json_util_get_int64(root, "change", MARKET_MILLI_MIN, MARKET_MILLI_MAX, &change_val) &&
              json_util_get_int64(root, "change_pct_bp", MARKET_PCT_BP_MIN, MARKET_PCT_BP_MAX, &pct_bp_val) &&
              json_util_get_bool(root, "market_open", &market_open) &&
              json_util_get_bool(root, "delayed", &delayed) &&
              json_util_get_int64(root, "quote_at", MARKET_VALID_EPOCH_MIN, MARKET_VALID_EPOCH_MAX, &quote_at);

    cJSON_Delete(root);

    if (!ok) {
        return false;
    }

    parsed.last = (api_milli_t)last_val;
    parsed.change = (api_milli_t)change_val;
    parsed.change_pct_bp = (int16_t)pct_bp_val;
    parsed.market_open = market_open;
    parsed.delayed = delayed;
    parsed.quote_at = quote_at;

    *out = parsed;
    return true;
}

static bool parse_instrument_fields(const cJSON *obj, api_instrument_t *out)
{
    if (obj == NULL || !cJSON_IsObject(obj) || out == NULL) {
        return false;
    }
    api_instrument_t tmp = {0};
    bool ok = json_util_get_string(obj, "instrument", tmp.instrument, sizeof(tmp.instrument), false) &&
              market_instrument_is_valid(tmp.instrument) &&
              json_util_get_string(obj, "name", tmp.name, sizeof(tmp.name), false);
    if (!ok) {
        return false;
    }
    *out = tmp;
    return true;
}

bool market_parse_lookup_json(const char *body, size_t body_len, market_lookup_result_t *out)
{
    if (out == NULL) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, MARKET_MAX_BODY_BYTES);
    if (root == NULL) {
        return false;
    }

    market_lookup_result_t res = {0};
    bool ambiguous = false;
    bool ok = json_util_get_bool(root, "ambiguous", &ambiguous);

    if (ok && !ambiguous) {
        ok = parse_instrument_fields(root, &res.single);
        res.single.ambiguous = false;
    } else if (ok && ambiguous) {
        const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "candidates");
        if (arr == NULL || !cJSON_IsArray(arr) || cJSON_GetArraySize(arr) <= 0) {
            ok = false;
        } else {
            res.ambiguous = true;
            const cJSON *item = NULL;
            cJSON_ArrayForEach(item, arr) {
                if (res.candidate_count >= MARKET_LOOKUP_MAX_CANDIDATES) {
                    break;
                }
                api_instrument_t cand = {0};
                if (!parse_instrument_fields(item, &cand)) {
                    ok = false;
                    break;
                }
                cand.ambiguous = true;
                res.candidates[res.candidate_count++] = cand;
            }
            if (res.candidate_count == 0U) {
                ok = false;
            }
        }
    }

    cJSON_Delete(root);

    if (!ok) {
        return false;
    }
    *out = res;
    return true;
}

void market_snapshot_init(market_snapshot_t *snap, const char *instrument, bool configured)
{
    if (snap == NULL) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    if (market_instrument_is_valid(instrument)) {
        snprintf(snap->instrument, sizeof(snap->instrument), "%s", instrument);
    } else {
        snprintf(snap->instrument, sizeof(snap->instrument), "%s", MARKET_DEFAULT_INSTRUMENT);
    }
    snap->status = configured ? MARKET_STATUS_LOADING : MARKET_STATUS_UNCONFIGURED;
}

void market_snapshot_apply_fetch(market_snapshot_t *snap,
                                 market_fetch_outcome_t outcome,
                                 int http_status,
                                 const api_quote_t *parsed_data,
                                 int64_t now_unix,
                                 int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }

    snap->last_http_status = http_status;

    if (outcome == MARKET_FETCH_OK && parsed_data != NULL) {
        snap->data = *parsed_data;
        snap->has_data = true;
        snap->fetched_at_unix = (now_unix >= MARKET_VALID_EPOCH_MIN) ? now_unix : 0;
        snap->fetched_at_mono_us = now_mono_us;
        snap->offline = false;
        snap->stale = false;
        if (parsed_data->market_open && now_unix >= MARKET_VALID_EPOCH_MIN &&
            parsed_data->quote_at >= MARKET_VALID_EPOCH_MIN &&
            (now_unix - parsed_data->quote_at) > MARKET_STALE_AGE_SEC) {
            snap->stale = true;
        }
        snap->status = snap->stale ? MARKET_STATUS_STALE : MARKET_STATUS_OK;
        return;
    }

    if (outcome == MARKET_FETCH_UNCONFIGURED) {
        snap->offline = false;
        snap->status = MARKET_STATUS_UNCONFIGURED;
        return;
    }

    if (outcome == MARKET_FETCH_OFFLINE) {
        snap->offline = true;
        snap->status = MARKET_STATUS_OFFLINE;
        return;
    }

    snap->offline = false;
    if (snap->has_data) {
        snap->stale = true;
        snap->status = MARKET_STATUS_STALE;
    } else {
        snap->stale = false;
        snap->status = MARKET_STATUS_ERROR;
    }
}

void market_snapshot_refresh_derived(market_snapshot_t *snap,
                                     bool wifi_connected,
                                     int64_t now_unix,
                                     int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }

    if (snap->has_data && !snap->stale && snap->data.market_open) {
        bool wall_stale = (now_unix >= MARKET_VALID_EPOCH_MIN) &&
                          (snap->data.quote_at >= MARKET_VALID_EPOCH_MIN) &&
                          ((now_unix - snap->data.quote_at) > MARKET_STALE_AGE_SEC);
        bool mono_stale = (now_mono_us > snap->fetched_at_mono_us) &&
                          ((now_mono_us - snap->fetched_at_mono_us) >
                           ((int64_t)MARKET_STALE_AGE_SEC * 1000000LL));
        if (wall_stale || mono_stale) {
            snap->stale = true;
        }
    }

    if (snap->status == MARKET_STATUS_UNCONFIGURED) {
        return;
    }

    if (!wifi_connected) {
        snap->offline = true;
        snap->status = MARKET_STATUS_OFFLINE;
        return;
    }

    snap->offline = false;
    if (snap->has_data) {
        snap->status = snap->stale ? MARKET_STATUS_STALE : MARKET_STATUS_OK;
    } else if (snap->status != MARKET_STATUS_ERROR) {
        snap->status = MARKET_STATUS_LOADING;
    }
}

market_fetch_outcome_t market_classify_http_result(int esp_err_val,
                                                   int http_status,
                                                   bool truncated,
                                                   bool tls_error,
                                                   bool parse_ok)
{
    if (truncated) {
        return MARKET_FETCH_PARSE;
    }
    if (tls_error) {
        return MARKET_FETCH_TLS;
    }
    if (http_status >= 200 && http_status < 300 && esp_err_val == 0) {
        return parse_ok ? MARKET_FETCH_OK : MARKET_FETCH_PARSE;
    }
    if (http_status == 400 || http_status == 404) {
        return MARKET_FETCH_INVALID_INSTRUMENT;
    }
    if (http_status == 429 || (http_status >= 500 && http_status <= 599)) {
        return MARKET_FETCH_HTTP_5XX;
    }
    if (http_status >= 400 && http_status < 500) {
        return MARKET_FETCH_HTTP_4XX;
    }
    if (esp_err_val != 0) {
        return MARKET_FETCH_NETWORK;
    }
    return MARKET_FETCH_PARSE;
}

market_badge_t market_derive_badge(const market_snapshot_t *snap)
{
    if (snap == NULL) {
        return MARKET_BADGE_ERROR;
    }
    if (snap->status == MARKET_STATUS_UNCONFIGURED) {
        return MARKET_BADGE_UNCONFIGURED;
    }
    if (snap->status == MARKET_STATUS_OFFLINE) {
        return snap->has_data ? MARKET_BADGE_CACHED : MARKET_BADGE_OFFLINE;
    }
    if (snap->status == MARKET_STATUS_STALE) {
        return MARKET_BADGE_CACHED;
    }
    if (snap->has_data) {
        if (!snap->data.market_open) {
            return MARKET_BADGE_CLOSED;
        }
        if (snap->data.delayed) {
            return MARKET_BADGE_DELAYED;
        }
        return MARKET_BADGE_LIVE;
    }
    if (snap->status == MARKET_STATUS_ERROR) {
        return MARKET_BADGE_ERROR;
    }
    return MARKET_BADGE_LOADING;
}

const char *market_badge_text(market_badge_t badge)
{
    switch (badge) {
    case MARKET_BADGE_LIVE:         return "实时";
    case MARKET_BADGE_DELAYED:      return "延迟";
    case MARKET_BADGE_CLOSED:       return "休市";
    case MARKET_BADGE_CACHED:       return "缓存";
    case MARKET_BADGE_OFFLINE:      return "离线";
    case MARKET_BADGE_UNCONFIGURED: return "未配置";
    case MARKET_BADGE_LOADING:      return "同步中";
    case MARKET_BADGE_ERROR:
    default:                        return "异常";
    }
}

uint32_t market_badge_color_hex(market_badge_t badge)
{
    switch (badge) {
    case MARKET_BADGE_LIVE:
        return MARKET_COLOR_DOT_LIVE;
    case MARKET_BADGE_DELAYED:
    case MARKET_BADGE_CACHED:
    case MARKET_BADGE_OFFLINE:
    case MARKET_BADGE_UNCONFIGURED:
        return MARKET_COLOR_DOT_AMBER;
    case MARKET_BADGE_ERROR:
        return MARKET_COLOR_RED;
    case MARKET_BADGE_CLOSED:
    case MARKET_BADGE_LOADING:
    default:
        return MARKET_COLOR_DOT_MUTED;
    }
}
