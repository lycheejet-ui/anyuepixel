/*
 * ShowAPI /3540-1 HTTPS 直连客户端实现
 */

#include "showapi_http.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "showapi_config.h"
#include "weather_logic.h"

#ifndef ANYUE_HOST_TEST
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls_errors.h"

static const char *TAG = "showapi_http";
#define SHOWAPI_HTTP_TIMEOUT_MS 12000
#endif

bool showapi_app_key_is_valid(const char *app_key)
{
    if (app_key == NULL || app_key[0] == '\0') {
        return false;
    }
    size_t len = strnlen(app_key, 128U);
    if (len == 0U || len >= 128U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)app_key[i];
        if (c <= 0x20U || c == 0x7FU || c == '&' || c == '?' || c == '#' || c == '"') {
            return false;
        }
    }
    return true;
}

bool showapi_http_build_url(const char *app_key,
                            double lon,
                            double lat,
                            char *out_url,
                            size_t out_cap)
{
    if (!showapi_app_key_is_valid(app_key) || out_url == NULL || out_cap == 0U) {
        return false;
    }
    if (!isfinite(lon) || lon < -180.0 || lon > 180.0 ||
        !isfinite(lat) || lat < -90.0 || lat > 90.0) {
        return false;
    }

    int n = snprintf(out_url, out_cap,
                     "%s?appKey=%s&lon=%.4f&lat=%.4f",
                     SHOWAPI_ENDPOINT_BASE, app_key, lon, lat);
    if (n <= 0 || (size_t)n >= out_cap) {
        out_url[0] = '\0';
        return false;
    }
    return true;
}

bool showapi_http_build_redacted_url(double lon,
                                     double lat,
                                     char *out_url,
                                     size_t out_cap)
{
    if (out_url == NULL || out_cap == 0U ||
        !isfinite(lon) || lon < -180.0 || lon > 180.0 ||
        !isfinite(lat) || lat < -90.0 || lat > 90.0) {
        return false;
    }
    int n = snprintf(out_url, out_cap,
                     "%s?appKey=***&lon=%.4f&lat=%.4f",
                     SHOWAPI_ENDPOINT_BASE, lon, lat);
    if (n <= 0 || (size_t)n >= out_cap) {
        out_url[0] = '\0';
        return false;
    }
    return true;
}

void showapi_redact_app_key(const char *input,
                            const char *app_key,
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
    if (app_key == NULL || app_key[0] == '\0') {
        snprintf(out, out_cap, "%s", input);
        return;
    }

    size_t klen = strlen(app_key);
    size_t dst = 0U;
    const char *p = input;

    while (*p != '\0' && (dst + 1U) < out_cap) {
        const char *hit = strstr(p, app_key);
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
        p = hit + klen;
    }
    out[dst] = '\0';
}

uint32_t showapi_http_parse_retry_after(const char *value)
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
} shttp_rx_ctx_t;

static esp_err_t shttp_event_handler(esp_http_client_event_t *evt)
{
    shttp_rx_ctx_t *ctx = (shttp_rx_ctx_t *)evt->user_data;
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
                uint32_t ra = showapi_http_parse_retry_after(evt->header_value);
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

esp_err_t showapi_http_fetch_current(const char *app_key,
                                     double lon,
                                     double lat,
                                     char *out_json,
                                     size_t out_json_cap,
                                     size_t *out_json_len,
                                     showapi_http_result_t *out_res)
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

    char url[SHOWAPI_URL_MAX_LEN];
    if (!showapi_http_build_url(app_key, lon, lat, url, sizeof(url))) {
        memset(url, 0, sizeof(url));
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t *raw = (uint8_t *)heap_caps_malloc(SHOWAPI_MAX_RAW_BYTES + 1U,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (raw == NULL) {
        raw = (uint8_t *)malloc(SHOWAPI_MAX_RAW_BYTES + 1U);
    }
    if (raw == NULL) {
        memset(url, 0, sizeof(url));
        ESP_LOGE(TAG, "分配 HTTPS 响应缓冲失败");
        return ESP_ERR_NO_MEM;
    }

    shttp_rx_ctx_t ctx = {
        .buf = raw,
        .cap = SHOWAPI_MAX_RAW_BYTES,
        .len = 0U,
    };

    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = SHOWAPI_HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = shttp_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    /* 初始化完成后立刻擦除栈上含 AppKey 的完整 URL */
    memset(url, 0, sizeof(url));

    if (client == NULL) {
        free(raw);
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "gzip");
    esp_http_client_set_post_field(client, "", 0);

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);

    showapi_http_result_t res = {
        .http_status = status,
        .raw_bytes = ctx.len,
        .json_bytes = 0U,
        .truncated = ctx.truncated,
        .tls_error = ctx.tls_error,
        .cert_error = ctx.cert_error,
        .is_gzip = ctx.is_gzip || showapi_bytes_look_like_gzip(raw, ctx.len),
        .gzip_error = false,
        .retry_after_sec = ctx.retry_after_sec,
    };

    if (err == ESP_OK && !ctx.truncated && status >= 200 && status < 300) {
        if (ctx.unsupported_encoding) {
            res.gzip_error = true;
        } else if (res.is_gzip) {
            size_t jlen = 0U;
            if (!showapi_decompress_gzip(raw, ctx.len, out_json, out_json_cap, &jlen)) {
                res.gzip_error = true;
                ESP_LOGW(TAG, "ShowAPI GZIP 解压失败或截断 (raw=%u B)", (unsigned)ctx.len);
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

    free(raw);

    if (out_res != NULL) {
        *out_res = res;
    }
    return err;
}
#endif
