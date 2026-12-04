/*
 * DataBull A 股行情纯 C 业务逻辑实现
 */

#include "market_logic.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "databull_http.h"
#include "json_util.h"

#define MARKET_MAX_VALID_PRICE         1e12
#define MARKET_STALE_MULTIPLIER        2LL
#define MARKET_RETRY_AFTER_CAP_SEC     3600U

static uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static bool extract_finite_json_number(const cJSON *obj, const char *key, double *out)
{
    if (obj == NULL || key == NULL || out == NULL) {
        return false;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (item == NULL || !cJSON_IsNumber(item)) {
        return false;
    }
    double val = item->valuedouble;
    if (!isfinite(val)) {
        return false;
    }
    *out = val;
    return true;
}

static bool quote_values_valid(const market_quote_t *q)
{
    if (q == NULL) {
        return false;
    }
    if (!databull_symbol_is_valid(q->symbol) ||
        !databull_tick_type_is_valid(q->tick_type) ||
        q->display_name[0] == '\0') {
        return false;
    }
    if (!isfinite(q->last_price) || !isfinite(q->last_close) ||
        !isfinite(q->change_amount) || !isfinite(q->change_percent)) {
        return false;
    }
    if (q->last_close <= 0.0 || q->last_close > MARKET_MAX_VALID_PRICE ||
        q->last_price < 0.0 || q->last_price > MARKET_MAX_VALID_PRICE) {
        return false;
    }
    return true;
}

bool market_instrument_is_valid(const char *instrument)
{
    if (instrument == NULL) {
        return false;
    }
    size_t len = strnlen(instrument, 24U);
    if (len == 0U || len >= 24U) {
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

market_parse_result_t market_parse_databull_tick_json(const char *body,
                                                      size_t body_len,
                                                      const char *symbol,
                                                      const char *tick_type,
                                                      const char *display_name,
                                                      int64_t fetch_timestamp_utc,
                                                      market_quote_t *out)
{
    if (out == NULL ||
        !databull_symbol_is_valid(symbol) ||
        !databull_tick_type_is_valid(tick_type) ||
        display_name == NULL || display_name[0] == '\0') {
        return MARKET_PARSE_ERROR;
    }

    cJSON *root = json_util_parse_object(body, body_len, MARKET_MAX_BODY_BYTES);
    if (root == NULL) {
        return MARKET_PARSE_ERROR;
    }

    /* 空对象 {} 表示上游当前无可用数据，单独区分以免被当成成功行情或语法损坏 */
    if (cJSON_GetArraySize(root) == 0) {
        cJSON_Delete(root);
        return MARKET_PARSE_EMPTY_OBJECT;
    }

    double last_price = 0.0;
    double last_close = 0.0;
    bool ok = extract_finite_json_number(root, "lastPrice", &last_price) &&
              extract_finite_json_number(root, "lastClose", &last_close);

    cJSON_Delete(root);

    if (!ok || !isfinite(last_price) || !isfinite(last_close) ||
        last_close <= 0.0 || last_close > MARKET_MAX_VALID_PRICE ||
        last_price < 0.0 || last_price > MARKET_MAX_VALID_PRICE) {
        return MARKET_PARSE_ERROR;
    }

    double change_amount = last_price - last_close;
    double change_percent = (change_amount / last_close) * 100.0;
    if (!isfinite(change_amount) || !isfinite(change_percent)) {
        return MARKET_PARSE_ERROR;
    }

    market_quote_t parsed;
    memset(&parsed, 0, sizeof(parsed));
    snprintf(parsed.symbol, sizeof(parsed.symbol), "%s", symbol);
    snprintf(parsed.tick_type, sizeof(parsed.tick_type), "%s", tick_type);
    snprintf(parsed.display_name, sizeof(parsed.display_name), "%s", display_name);
    parsed.last_price = last_price;
    parsed.last_close = last_close;
    parsed.change_amount = change_amount;
    parsed.change_percent = change_percent;
    parsed.fetch_timestamp = (fetch_timestamp_utc >= MARKET_VALID_EPOCH_MIN &&
                              fetch_timestamp_utc <= MARKET_VALID_EPOCH_MAX)
                                 ? fetch_timestamp_utc
                                 : 0LL;

    *out = parsed;
    return MARKET_PARSE_OK;
}

market_direction_t market_direction_from_change(double change_amount)
{
    if (!isfinite(change_amount) || change_amount == 0.0) {
        return MARKET_DIR_FLAT;
    }
    return (change_amount > 0.0) ? MARKET_DIR_UP : MARKET_DIR_DOWN;
}

uint32_t market_cn_color_hex(double change_amount)
{
    market_direction_t dir = market_direction_from_change(change_amount);
    if (dir == MARKET_DIR_UP) {
        return MARKET_COLOR_RED;
    }
    if (dir == MARKET_DIR_DOWN) {
        return MARKET_COLOR_GREEN;
    }
    return MARKET_COLOR_FLAT;
}

bool market_format_price(double price, char *out, size_t out_cap)
{
    if (out == NULL || out_cap < 5U || !isfinite(price) ||
        price < 0.0 || price > MARKET_MAX_VALID_PRICE) {
        return false;
    }
    int n = snprintf(out, out_cap, "%.2f", price);
    return n > 0 && (size_t)n < out_cap;
}

bool market_format_change_amount(double change_amount, char *out, size_t out_cap)
{
    if (out == NULL || out_cap < 6U || !isfinite(change_amount)) {
        return false;
    }
    int n = 0;
    if (change_amount > 0.0) {
        n = snprintf(out, out_cap, "+%.2f", change_amount);
    } else if (change_amount < 0.0) {
        n = snprintf(out, out_cap, "-%.2f", fabs(change_amount));
    } else {
        n = snprintf(out, out_cap, "0.00");
    }
    return n > 0 && (size_t)n < out_cap;
}

bool market_format_change_percent(double change_percent, char *out, size_t out_cap)
{
    if (out == NULL || out_cap < 7U || !isfinite(change_percent)) {
        return false;
    }
    int n = 0;
    if (change_percent > 0.0) {
        n = snprintf(out, out_cap, "+%.2f%%", change_percent);
    } else if (change_percent < 0.0) {
        n = snprintf(out, out_cap, "-%.2f%%", fabs(change_percent));
    } else {
        n = snprintf(out, out_cap, "0.00%%");
    }
    return n > 0 && (size_t)n < out_cap;
}

bool market_format_delta_pair(double change_amount,
                              double change_percent,
                              char *out,
                              size_t out_cap)
{
    if (out == NULL || out_cap < 16U) {
        return false;
    }
    char amt_buf[24];
    char pct_buf[24];
    if (!market_format_change_amount(change_amount, amt_buf, sizeof(amt_buf)) ||
        !market_format_change_percent(change_percent, pct_buf, sizeof(pct_buf))) {
        return false;
    }
    int n = snprintf(out, out_cap, "%s  %s", amt_buf, pct_buf);
    return n > 0 && (size_t)n < out_cap;
}

bool market_format_fetch_hhmm_cst(int64_t fetch_utc, char *out, size_t out_cap)
{
    if (out == NULL || out_cap < 6U ||
        fetch_utc < MARKET_VALID_EPOCH_MIN || fetch_utc > MARKET_VALID_EPOCH_MAX) {
        return false;
    }
    time_t cst = (time_t)(fetch_utc + MARKET_CST_OFFSET_SEC);
    struct tm tm_cst = {0};
    if (gmtime_r(&cst, &tm_cst) == NULL) {
        return false;
    }
    int n = snprintf(out, out_cap, "%02d:%02d", tm_cst.tm_hour, tm_cst.tm_min);
    return n == 5;
}

market_fetch_outcome_t market_classify_http_result(int esp_err_val,
                                                   int http_status,
                                                   bool truncated,
                                                   bool tls_error,
                                                   market_parse_result_t parse_res)
{
    if (esp_err_val != 0 || tls_error) {
        return MARKET_FETCH_NETWORK_ERROR;
    }
    if (http_status == 401) {
        return MARKET_FETCH_AUTH_ERROR;
    }
    if (http_status == 403) {
        return MARKET_FETCH_PERMISSION_ERROR;
    }
    if (http_status == 429) {
        return MARKET_FETCH_RATE_LIMITED;
    }
    if (http_status >= 500 || http_status <= 0) {
        return MARKET_FETCH_NETWORK_ERROR;
    }
    if (http_status != 200) {
        return MARKET_FETCH_NETWORK_ERROR;
    }
    if (truncated) {
        return MARKET_FETCH_PARSE_ERROR;
    }
    if (parse_res == MARKET_PARSE_EMPTY_OBJECT) {
        return MARKET_FETCH_DATA_UNAVAILABLE;
    }
    if (parse_res != MARKET_PARSE_OK) {
        return MARKET_FETCH_PARSE_ERROR;
    }
    return MARKET_FETCH_OK;
}

void market_snapshot_init(market_snapshot_t *snap,
                          bool token_configured,
                          bool wifi_connected)
{
    if (snap == NULL) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    snprintf(snap->quote.symbol, sizeof(snap->quote.symbol), "%s", DATABULL_DEFAULT_SYMBOL);
    snprintf(snap->quote.tick_type, sizeof(snap->quote.tick_type), "%s", DATABULL_DEFAULT_TICK_TYPE);
    snprintf(snap->quote.display_name, sizeof(snap->quote.display_name), "%s", DATABULL_DEFAULT_DISPLAY_NAME);
    snap->token_configured = token_configured;
    snap->wifi_connected = wifi_connected;

    if (!token_configured) {
        snap->state = MARKET_STATE_NOT_CONFIGURED;
    } else if (!wifi_connected) {
        snap->state = MARKET_STATE_WAITING_FOR_WIFI;
    } else {
        snap->state = MARKET_STATE_CONNECTING;
    }
}

void market_snapshot_restore_cache(market_snapshot_t *snap,
                                   const market_quote_t *cached_quote)
{
    if (snap == NULL || !quote_values_valid(cached_quote)) {
        return;
    }
    snap->quote = *cached_quote;
    snap->has_data = true;
    snap->from_cache = true;
    snap->stale = false;
    snap->state = snap->token_configured ? MARKET_STATE_CACHED : MARKET_STATE_NOT_CONFIGURED;
}

void market_snapshot_set_connecting(market_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    if (!snap->token_configured) {
        snap->state = MARKET_STATE_NOT_CONFIGURED;
        return;
    }
    if (!snap->wifi_connected) {
        snap->state = snap->has_data ? MARKET_STATE_CACHED : MARKET_STATE_WAITING_FOR_WIFI;
        return;
    }
    snap->state = MARKET_STATE_CONNECTING;
}

void market_snapshot_apply_fetch(market_snapshot_t *snap,
                                 market_fetch_outcome_t outcome,
                                 int http_status,
                                 uint32_t retry_after_sec,
                                 const market_quote_t *parsed_quote,
                                 int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }
    snap->last_http_status = http_status;
    snap->retry_after_sec = retry_after_sec;

    if (outcome == MARKET_FETCH_OK && quote_values_valid(parsed_quote)) {
        snap->quote = *parsed_quote;
        snap->has_data = true;
        snap->from_cache = false;
        snap->stale = false;
        snap->last_success_mono_us = now_mono_us;
        snap->state = MARKET_STATE_FRESH;
        return;
    }

    /* 任何失败分支都不允许清空或归零既有有效缓存 */
    snap->from_cache = snap->has_data;

    switch (outcome) {
    case MARKET_FETCH_NOT_CONFIGURED:
        snap->state = MARKET_STATE_NOT_CONFIGURED;
        break;
    case MARKET_FETCH_OFFLINE:
        snap->wifi_connected = false;
        snap->state = snap->has_data ? MARKET_STATE_CACHED : MARKET_STATE_WAITING_FOR_WIFI;
        break;
    case MARKET_FETCH_AUTH_ERROR:
        snap->state = MARKET_STATE_AUTH_ERROR;
        break;
    case MARKET_FETCH_PERMISSION_ERROR:
        snap->state = MARKET_STATE_PERMISSION_ERROR;
        break;
    case MARKET_FETCH_RATE_LIMITED:
        snap->state = MARKET_STATE_RATE_LIMITED;
        break;
    case MARKET_FETCH_DATA_UNAVAILABLE:
        snap->state = MARKET_STATE_DATA_UNAVAILABLE;
        break;
    case MARKET_FETCH_PARSE_ERROR:
        snap->state = MARKET_STATE_PARSE_ERROR;
        break;
    case MARKET_FETCH_NETWORK_ERROR:
    default:
        snap->state = MARKET_STATE_NETWORK_ERROR;
        break;
    }
}

void market_snapshot_refresh_derived(market_snapshot_t *snap,
                                     bool wifi_connected,
                                     int64_t now_utc,
                                     int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }
    snap->wifi_connected = wifi_connected;

    if (!snap->token_configured) {
        snap->state = MARKET_STATE_NOT_CONFIGURED;
        return;
    }

    if (snap->has_data) {
        int64_t stale_threshold_ms = (int64_t)MARKET_REFRESH_INTERVAL_MS * MARKET_STALE_MULTIPLIER;
        bool is_stale = false;
        if (snap->last_success_mono_us > 0 && now_mono_us >= snap->last_success_mono_us) {
            is_stale = ((now_mono_us - snap->last_success_mono_us) >= stale_threshold_ms * 1000LL);
        } else if (snap->quote.fetch_timestamp >= MARKET_VALID_EPOCH_MIN &&
                   now_utc >= snap->quote.fetch_timestamp) {
            is_stale = ((now_utc - snap->quote.fetch_timestamp) * 1000LL >= stale_threshold_ms);
        }
        snap->stale = is_stale;

        if ((snap->state == MARKET_STATE_FRESH || snap->state == MARKET_STATE_CACHED) && is_stale) {
            snap->state = MARKET_STATE_STALE;
        }
        /* 若之前是待联网而 Wi-Fi 恢复但尚未请求新数据，保持 CACHED/STALE 可见 */
        if (snap->state == MARKET_STATE_WAITING_FOR_WIFI) {
            snap->state = snap->stale ? MARKET_STATE_STALE : MARKET_STATE_CACHED;
        }
        return;
    }

    if (!wifi_connected) {
        if (snap->state == MARKET_STATE_CONNECTING ||
            snap->state == MARKET_STATE_FRESH ||
            snap->state == MARKET_STATE_CACHED ||
            snap->state == MARKET_STATE_STALE) {
            snap->state = MARKET_STATE_WAITING_FOR_WIFI;
        }
    } else if (snap->state == MARKET_STATE_WAITING_FOR_WIFI) {
        snap->state = MARKET_STATE_CONNECTING;
    }
}

const char *market_state_badge_text(market_status_t state)
{
    switch (state) {
    case MARKET_STATE_NOT_CONFIGURED:
        return "未配置";
    case MARKET_STATE_WAITING_FOR_WIFI:
        return "待联网";
    case MARKET_STATE_CONNECTING:
        return "连接中";
    case MARKET_STATE_FRESH:
        return "已更新";
    case MARKET_STATE_CACHED:
        return "缓存";
    case MARKET_STATE_STALE:
        return "已过期";
    case MARKET_STATE_AUTH_ERROR:
        return "认证失败";
    case MARKET_STATE_PERMISSION_ERROR:
        return "无权限";
    case MARKET_STATE_RATE_LIMITED:
        return "限流";
    case MARKET_STATE_DATA_UNAVAILABLE:
        return "暂无数据";
    case MARKET_STATE_NETWORK_ERROR:
        return "网络异常";
    case MARKET_STATE_PARSE_ERROR:
        return "解析异常";
    default:
        return "异常";
    }
}

uint32_t market_state_dot_color(market_status_t state)
{
    switch (state) {
    case MARKET_STATE_FRESH:
        return MARKET_COLOR_DOT_LIVE;
    case MARKET_STATE_CONNECTING:
    case MARKET_STATE_CACHED:
    case MARKET_STATE_STALE:
    case MARKET_STATE_RATE_LIMITED:
    case MARKET_STATE_DATA_UNAVAILABLE:
        return MARKET_COLOR_DOT_AMBER;
    case MARKET_STATE_AUTH_ERROR:
    case MARKET_STATE_PERMISSION_ERROR:
    case MARKET_STATE_NETWORK_ERROR:
    case MARKET_STATE_PARSE_ERROR:
        return MARKET_COLOR_DOT_ERR;
    case MARKET_STATE_NOT_CONFIGURED:
    case MARKET_STATE_WAITING_FOR_WIFI:
    default:
        return MARKET_COLOR_DOT_MUTED;
    }
}

void market_scheduler_init(market_scheduler_t *sched, bool token_configured)
{
    if (sched == NULL) {
        return;
    }
    memset(sched, 0, sizeof(*sched));
    sched->token_configured = token_configured;
}

void market_scheduler_seed_cache(market_scheduler_t *sched, int64_t fetch_timestamp_utc)
{
    if (sched == NULL) {
        return;
    }
    sched->has_cache = true;
    sched->has_mono_fetch = false;
    sched->last_success_utc = fetch_timestamp_utc;
}

bool market_scheduler_cache_is_expired(const market_scheduler_t *sched,
                                       int64_t now_utc,
                                       int64_t now_mono_us)
{
    if (sched == NULL || !sched->has_cache) {
        return true;
    }
    int64_t interval_ms = (int64_t)MARKET_REFRESH_INTERVAL_MS;
    if (sched->has_mono_fetch) {
        if (now_mono_us < sched->last_success_mono_us) {
            return true;
        }
        return (now_mono_us - sched->last_success_mono_us) >= (interval_ms * 1000LL);
    }

    /* 来自开机 NVS 缓存恢复：若 RTC 已校准，按 UTC 差值判断 5 分钟窗口；否则触发一次同步 */
    if (sched->last_success_utc >= MARKET_VALID_EPOCH_MIN &&
        now_utc >= MARKET_VALID_EPOCH_MIN &&
        now_utc >= sched->last_success_utc) {
        return ((now_utc - sched->last_success_utc) * 1000LL) >= interval_ms;
    }
    return true;
}

static bool scheduler_can_launch(const market_scheduler_t *sched,
                                 bool wifi_connected,
                                 int64_t now_utc,
                                 int64_t now_mono_us)
{
    if (sched == NULL || !sched->token_configured || !wifi_connected) {
        return false;
    }
    if (sched->in_flight || sched->auth_or_perm_latched) {
        return false;
    }
    if (sched->rate_limit_until_mono_us > 0 && now_mono_us < sched->rate_limit_until_mono_us) {
        return false;
    }
    if (sched->backoff_until_mono_us > 0 && now_mono_us < sched->backoff_until_mono_us) {
        return false;
    }
    return market_scheduler_cache_is_expired(sched, now_utc, now_mono_us);
}

bool market_scheduler_on_enter(market_scheduler_t *sched,
                               bool wifi_connected,
                               int64_t now_utc,
                               int64_t now_mono_us)
{
    if (sched == NULL) {
        return false;
    }
    sched->foreground_active = true;
    return scheduler_can_launch(sched, wifi_connected, now_utc, now_mono_us);
}

void market_scheduler_on_leave(market_scheduler_t *sched)
{
    if (sched == NULL) {
        return;
    }
    sched->foreground_active = false;
}

bool market_scheduler_on_tick(market_scheduler_t *sched,
                              bool wifi_connected,
                              int64_t now_utc,
                              int64_t now_mono_us)
{
    if (sched == NULL || !sched->foreground_active) {
        return false;
    }
    return scheduler_can_launch(sched, wifi_connected, now_utc, now_mono_us);
}

bool market_scheduler_on_wifi_connected(market_scheduler_t *sched,
                                        int64_t now_utc,
                                        int64_t now_mono_us)
{
    if (sched == NULL) {
        return false;
    }
    /* Wi-Fi 重新获得 IP 时清零临时网络退避（保留 429 限流与 401/403 锁定） */
    sched->consecutive_transient_errors = 0U;
    sched->backoff_until_mono_us = 0;
    if (!sched->foreground_active) {
        return false;
    }
    return scheduler_can_launch(sched, true, now_utc, now_mono_us);
}

void market_scheduler_mark_started(market_scheduler_t *sched)
{
    if (sched != NULL) {
        sched->in_flight = true;
    }
}

void market_scheduler_mark_finished(market_scheduler_t *sched,
                                    market_fetch_outcome_t outcome,
                                    uint32_t retry_after_sec,
                                    int64_t now_utc,
                                    int64_t now_mono_us)
{
    if (sched == NULL) {
        return;
    }
    sched->in_flight = false;

    if (outcome == MARKET_FETCH_OK) {
        sched->has_cache = true;
        sched->has_mono_fetch = true;
        sched->last_success_mono_us = now_mono_us;
        sched->last_success_utc = now_utc;
        sched->consecutive_transient_errors = 0U;
        sched->backoff_until_mono_us = 0;
        sched->rate_limit_until_mono_us = 0;
        return;
    }

    if (outcome == MARKET_FETCH_AUTH_ERROR || outcome == MARKET_FETCH_PERMISSION_ERROR) {
        /* 401/403 属于配置或账号权限错误，立即停止自动重试 */
        sched->auth_or_perm_latched = true;
        return;
    }

    if (outcome == MARKET_FETCH_RATE_LIMITED) {
        uint32_t min_wait = MARKET_REFRESH_INTERVAL_MS / 1000U;
        uint32_t wait_sec = (retry_after_sec > min_wait) ? retry_after_sec : min_wait;
        if (wait_sec > MARKET_RETRY_AFTER_CAP_SEC) {
            wait_sec = MARKET_RETRY_AFTER_CAP_SEC;
        }
        sched->rate_limit_until_mono_us = now_mono_us + (int64_t)wait_sec * 1000000LL;
        return;
    }

    if (outcome == MARKET_FETCH_NETWORK_ERROR ||
        outcome == MARKET_FETCH_DATA_UNAVAILABLE ||
        outcome == MARKET_FETCH_PARSE_ERROR) {
        if (sched->consecutive_transient_errors < 10U) {
            sched->consecutive_transient_errors++;
        }
        uint32_t backoff_sec = 30U;
        if (sched->consecutive_transient_errors == 2U) {
            backoff_sec = 60U;
        } else if (sched->consecutive_transient_errors == 3U) {
            backoff_sec = 120U;
        } else if (sched->consecutive_transient_errors >= 4U) {
            backoff_sec = MARKET_REFRESH_INTERVAL_MS / 1000U;
        }
        sched->backoff_until_mono_us = now_mono_us + (int64_t)backoff_sec * 1000000LL;
    }
}

bool market_cache_encode(const market_quote_t *quote, market_nvs_blob_t *out_blob)
{
    if (!quote_values_valid(quote) || out_blob == NULL) {
        return false;
    }
    memset(out_blob, 0, sizeof(*out_blob));
    out_blob->magic = MARKET_NVS_MAGIC;
    out_blob->cache_version = MARKET_NVS_CACHE_VERSION;
    snprintf(out_blob->symbol, sizeof(out_blob->symbol), "%s", quote->symbol);
    snprintf(out_blob->tick_type, sizeof(out_blob->tick_type), "%s", quote->tick_type);
    snprintf(out_blob->display_name, sizeof(out_blob->display_name), "%s", quote->display_name);
    out_blob->last_price = quote->last_price;
    out_blob->last_close = quote->last_close;
    out_blob->change_amount = quote->change_amount;
    out_blob->change_percent = quote->change_percent;
    out_blob->fetch_timestamp = quote->fetch_timestamp;
    out_blob->crc32 = crc32_ieee((const uint8_t *)out_blob,
                                 offsetof(market_nvs_blob_t, crc32));
    return true;
}

bool market_cache_decode(const market_nvs_blob_t *blob, market_quote_t *out_quote)
{
    if (blob == NULL || out_quote == NULL) {
        return false;
    }
    if (blob->magic != MARKET_NVS_MAGIC ||
        blob->cache_version != MARKET_NVS_CACHE_VERSION) {
        return false;
    }
    uint32_t expected_crc = crc32_ieee((const uint8_t *)blob,
                                       offsetof(market_nvs_blob_t, crc32));
    if (blob->crc32 != expected_crc) {
        return false;
    }

    market_quote_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    memcpy(tmp.symbol, blob->symbol, sizeof(tmp.symbol));
    tmp.symbol[sizeof(tmp.symbol) - 1U] = '\0';
    memcpy(tmp.tick_type, blob->tick_type, sizeof(tmp.tick_type));
    tmp.tick_type[sizeof(tmp.tick_type) - 1U] = '\0';
    memcpy(tmp.display_name, blob->display_name, sizeof(tmp.display_name));
    tmp.display_name[sizeof(tmp.display_name) - 1U] = '\0';
    tmp.last_price = blob->last_price;
    tmp.last_close = blob->last_close;
    tmp.change_amount = blob->change_amount;
    tmp.change_percent = blob->change_percent;
    tmp.fetch_timestamp = blob->fetch_timestamp;

    if (!quote_values_valid(&tmp)) {
        return false;
    }

    *out_quote = tmp;
    return true;
}
