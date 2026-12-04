/*
 * DataBull 实时 Tick HTTPS 直连客户端实现
 */

#include "databull_http.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "databull_config.h"

#ifndef ANYUE_HOST_TEST
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls_errors.h"
#include "zlib.h"

static const char *TAG = "databull_http";
#define DATABULL_HTTP_TIMEOUT_MS 12000
#endif

bool databull_token_is_valid(const char *token)
{
    if (token == NULL || token[0] == '\0') {
        return false;
    }
    size_t len = strnlen(token, 256U);
    if (len == 0U || len >= 256U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)token[i];
        if (c <= 0x20U || c == 0x7FU) {
            return false;
        }
    }
    return true;
}

bool databull_symbol_is_valid(const char *symbol)
{
    if (symbol == NULL) {
        return false;
    }
    size_t len = strnlen(symbol, 16U);
    /* DataBull 接口要求 4-8 个字符，且不得带 SSE: 前缀 */
    if (len < 4U || len > 8U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)symbol[i];
        bool ok = (c >= '0' && c <= '9') ||
                  (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z');
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool databull_tick_type_is_valid(const char *tick_type)
{
    if (tick_type == NULL) {
        return false;
    }
    return strcmp(tick_type, "index") == 0 ||
           strcmp(tick_type, "stock") == 0 ||
           strcmp(tick_type, "etf") == 0;
}

bool databull_http_build_url(const char *symbol,
                             const char *tick_type,
                             char *out_url,
                             size_t out_cap)
{
    if (!databull_symbol_is_valid(symbol) ||
        !databull_tick_type_is_valid(tick_type) ||
        out_url == NULL || out_cap == 0U) {
        return false;
    }

    int n = snprintf(out_url, out_cap,
                     "%s?symbol=%s&tick_type=%s",
                     DATABULL_ENDPOINT_BASE, symbol, tick_type);
    if (n <= 0 || (size_t)n >= out_cap) {
        out_url[0] = '\0';
        return false;
    }
    return true;
}

bool databull_http_build_auth_header(const char *token,
                                     char *out_hdr,
                                     size_t out_cap)
{
    if (!databull_token_is_valid(token) || out_hdr == NULL || out_cap == 0U) {
        return false;
    }
    int n = snprintf(out_hdr, out_cap, "Bearer %s", token);
    if (n <= 0 || (size_t)n >= out_cap) {
        memset(out_hdr, 0, out_cap);
        return false;
    }
    return true;
}

void databull_redact_token(const char *input,
                           const char *token,
                           char *out,
                           size_t out_cap)
{
    if (out == NULL || out_cap == 0U) {
        return;
    }
    if (input == NULL) {
        out[0] = '\0';
        return;
    }
    if (token == NULL || token[0] == '\0') {
        snprintf(out, out_cap, "%s", input);
        return;
    }

    size_t tlen = strlen(token);
    size_t dst = 0U;
    const char *p = input;

    while (*p != '\0' && (dst + 1U) < out_cap) {
        const char *hit = strstr(p, token);
        if (hit == NULL) {
            size_t rem = strlen(p);
            size_t copy = (rem < (out_cap - 1U - dst)) ? rem : (out_cap - 1U - dst);
            memcpy(out + dst, p, copy);
            dst += copy;
            break;
        }
        size_t prefix_len = (size_t)(hit - p);
        size_t copy = (prefix_len < (out_cap - 1U - dst)) ? prefix_len : (out_cap - 1U - dst);
        memcpy(out + dst, p, copy);
        dst += copy;

        if ((dst + 3U) < out_cap) {
            memcpy(out + dst, "***", 3U);
            dst += 3U;
        }
        p = hit + tlen;
    }
    out[dst] = '\0';
}

uint32_t databull_http_parse_retry_after(const char *value)
{
    if (value == NULL) {
        return 0U;
    }
    while (*value != '\0' && isspace((unsigned char)*value)) {
        value++;
    }
    if (!isdigit((unsigned char)*value)) {
        return 0U;
    }
    unsigned long sec = 0UL;
    while (isdigit((unsigned char)*value)) {
        sec = sec * 10UL + (unsigned long)(*value - '0');
        if (sec > 3600UL) {
            return 3600U;
        }
        value++;
    }
    return (uint32_t)sec;
}

#ifndef ANYUE_HOST_TEST

static bool ascii_strcasestr_contains(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL || needle[0] == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static bool ascii_strcasecmp_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static bool databull_bytes_look_like_gzip(const uint8_t *raw, size_t raw_len)
{
    return raw != NULL && raw_len >= 2U && raw[0] == 0x1FU && raw[1] == 0x8BU;
}

static bool databull_decompress_gzip(const uint8_t *raw,
                                     size_t raw_len,
                                     char *out_json,
                                     size_t out_cap,
                                     size_t *out_len)
{
    if (raw == NULL || raw_len == 0U || out_json == NULL || out_cap < 2U) {
        return false;
    }
    z_stream strm;
    memset(&strm, 0, sizeof(strm));
    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        return false;
    }

    strm.next_in = (Bytef *)raw;
    strm.avail_in = (uInt)raw_len;
    strm.next_out = (Bytef *)out_json;
    strm.avail_out = (uInt)(out_cap - 1U);

    int ret = inflate(&strm, Z_FINISH);
    size_t produced = (size_t)strm.total_out;
    inflateEnd(&strm);

    if (ret != Z_STREAM_END || produced == 0U || produced >= out_cap) {
        out_json[0] = '\0';
        return false;
    }

    out_json[produced] = '\0';
    if (out_len != NULL) {
        *out_len = produced;
    }
    return true;
}

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t len;
    bool truncated;
    bool tls_error;
    bool cert_error;
    bool is_gzip;
    bool unsupported_encoding;
    uint32_t retry_after_sec;
} dbhttp_rx_ctx_t;

static esp_err_t dbhttp_event_handler(esp_http_client_event_t *evt)
{
    dbhttp_rx_ctx_t *ctx = (dbhttp_rx_ctx_t *)evt->user_data;
    if (ctx == NULL) {
        return ESP_OK;
    }

    if (evt->event_id == HTTP_EVENT_ERROR) {
        if (evt->data != NULL && evt->data_len >= (int)sizeof(esp_tls_last_error_t)) {
            const esp_tls_last_error_t *tls = (const esp_tls_last_error_t *)evt->data;
            if (tls->last_error != ESP_OK || tls->esp_tls_error_code != 0 || tls->esp_tls_flags != 0) {
                ctx->tls_error = true;
            }
            if (tls->esp_tls_flags != 0) {
                ctx->cert_error = true;
                ESP_LOGE(TAG, "HTTPS 证书校验失败 (flags=0x%x)", tls->esp_tls_flags);
            }
        }
        return ESP_OK;
    }

    if (evt->event_id == HTTP_EVENT_ON_HEADER) {
        if (evt->header_key != NULL && evt->header_value != NULL) {
            if (ascii_strcasecmp_eq(evt->header_key, "Content-Encoding")) {
                if (ascii_strcasestr_contains(evt->header_value, "gzip")) {
                    ctx->is_gzip = true;
                } else if (!ascii_strcasecmp_eq(evt->header_value, "identity") &&
                           evt->header_value[0] != '\0') {
                    ctx->unsupported_encoding = true;
                }
            } else if (ascii_strcasecmp_eq(evt->header_key, "Retry-After")) {
                uint32_t ra = databull_http_parse_retry_after(evt->header_value);
                if (ra > 0U) {
                    ctx->retry_after_sec = ra;
                }
            }
        }
        return ESP_OK;
    }

    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) {
        return ESP_OK;
    }

    size_t room = (ctx->len < ctx->cap) ? (ctx->cap - ctx->len) : 0U;
    size_t copy = ((size_t)evt->data_len < room) ? (size_t)evt->data_len : room;
    if (copy > 0U && ctx->buf != NULL) {
        memcpy(ctx->buf + ctx->len, evt->data, copy);
        ctx->len += copy;
    }
    if ((size_t)evt->data_len > copy) {
        ctx->truncated = true;
    }
    return ESP_OK;
}

esp_err_t databull_http_fetch_tick(const char *token,
                                   const char *symbol,
                                   const char *tick_type,
                                   char *out_json,
                                   size_t out_json_cap,
                                   size_t *out_json_len,
                                   databull_http_result_t *out_res)
{
    if (out_json != NULL && out_json_cap > 0U) {
        out_json[0] = '\0';
    }
    if (out_json_len != NULL) {
        *out_json_len = 0U;
    }
    if (out_res != NULL) {
        memset(out_res, 0, sizeof(*out_res));
    }
    if (out_json == NULL || out_json_cap < 2U) {
        return ESP_ERR_INVALID_ARG;
    }

    char url[DATABULL_URL_MAX_LEN];
    if (!databull_http_build_url(symbol, tick_type, url, sizeof(url))) {
        return ESP_ERR_INVALID_ARG;
    }

    char auth_hdr[DATABULL_AUTH_HEADER_MAX_LEN];
    if (!databull_http_build_auth_header(token, auth_hdr, sizeof(auth_hdr))) {
        memset(auth_hdr, 0, sizeof(auth_hdr));
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t *raw = (uint8_t *)heap_caps_malloc(MARKET_MAX_BODY_BYTES + 1U,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (raw == NULL) {
        raw = (uint8_t *)malloc(MARKET_MAX_BODY_BYTES + 1U);
    }
    if (raw == NULL) {
        memset(auth_hdr, 0, sizeof(auth_hdr));
        ESP_LOGE(TAG, "分配 HTTPS 响应缓冲失败");
        return ESP_ERR_NO_MEM;
    }

    dbhttp_rx_ctx_t ctx = {
        .buf = raw,
        .cap = MARKET_MAX_BODY_BYTES,
        .len = 0U,
    };

    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = DATABULL_HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = dbhttp_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        memset(auth_hdr, 0, sizeof(auth_hdr));
        free(raw);
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", auth_hdr);
    /* 设置完成后立即擦除栈上的 Bearer Token 缓冲 */
    memset(auth_hdr, 0, sizeof(auth_hdr));
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "gzip");

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);

    databull_http_result_t res = {
        .http_status = status,
        .raw_bytes = ctx.len,
        .json_bytes = 0U,
        .truncated = ctx.truncated,
        .tls_error = ctx.tls_error,
        .cert_error = ctx.cert_error,
        .is_gzip = ctx.is_gzip || databull_bytes_look_like_gzip(raw, ctx.len),
        .gzip_error = false,
        .retry_after_sec = ctx.retry_after_sec,
    };

    if (err == ESP_OK && !ctx.truncated && status >= 200 && status < 300) {
        if (ctx.unsupported_encoding) {
            res.gzip_error = true;
        } else if (res.is_gzip) {
            size_t jlen = 0U;
            if (!databull_decompress_gzip(raw, ctx.len, out_json, out_json_cap, &jlen)) {
                res.gzip_error = true;
                ESP_LOGW(TAG, "DataBull GZIP 解压失败 (raw=%u B)", (unsigned)ctx.len);
            } else {
                res.json_bytes = jlen;
                if (out_json_len != NULL) {
                    *out_json_len = jlen;
                }
            }
        } else {
            if (ctx.len == 0U || ctx.len >= out_json_cap) {
                res.truncated = true;
            } else {
                memcpy(out_json, raw, ctx.len);
                out_json[ctx.len] = '\0';
                res.json_bytes = ctx.len;
                if (out_json_len != NULL) {
                    *out_json_len = ctx.len;
                }
            }
        }
    } else if (ctx.truncated && res.is_gzip) {
        res.gzip_error = true;
    }

    ESP_LOGI(TAG, "GET symbol=%s type=%s err=0x%x status=%d raw=%uB tls=%d cert=%d",
             symbol, tick_type, (unsigned)err, status, (unsigned)ctx.len,
             res.tls_error ? 1 : 0, res.cert_error ? 1 : 0);

    free(raw);

    if (out_res != NULL) {
        *out_res = res;
    }
    return err;
}

#endif
