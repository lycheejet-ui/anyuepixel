/*
 * DeepSeek Chat Completions HTTPS 传输层实现
 *
 * 设计约束：
 *  - 只使用 esp_http_client + esp_crt_bundle，不新建 Wi-Fi/HTTP 抽象；
 *  - 非流式（stream=false），一次性接收完整响应；
 *  - 单次请求只允许一次有界重试，且仅针对网络错误与 5xx；
 *  - Authorization 头设置后立即擦除栈缓冲，任何日志都不输出密钥。
 */

#include "deepseek_client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chat_config.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls_errors.h"

#if defined(__has_include)
#if __has_include("deepseek_secrets.h")
#include "deepseek_secrets.h"
#include "api_config.h"
#endif
#endif

#ifndef DEEPSEEK_API_KEY
#define DEEPSEEK_API_KEY ""
#endif

static const char *TAG = "deepseek";

#define DEEPSEEK_AUTH_HDR_MAX 256U

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    bool truncated;
    bool tls_error;
    bool gzip_unexpected;
} ds_rx_ctx_t;

static bool ascii_ieq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

bool deepseek_client_is_configured(void)
{
    api_cfg_t cfg;
    api_config_get(API_SVC_CHAT, &cfg);
    const char *key = cfg.key;
    if (key == NULL) {
        return false;
    }
    size_t len = strnlen(key, API_CFG_KEY_MAX);
    if (len < 8U || len >= 512U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)key[i];
        if (c <= 0x20U || c == 0x7FU) {
            return false;
        }
    }
    return true;
}

static esp_err_t ds_event_handler(esp_http_client_event_t *evt)
{
    ds_rx_ctx_t *ctx = (ds_rx_ctx_t *)evt->user_data;
    if (ctx == NULL) {
        return ESP_OK;
    }

    if (evt->event_id == HTTP_EVENT_ERROR) {
        if (evt->data != NULL && evt->data_len >= (int)sizeof(esp_tls_last_error_t)) {
            const esp_tls_last_error_t *tls = (const esp_tls_last_error_t *)evt->data;
            if (tls->last_error != ESP_OK || tls->esp_tls_error_code != 0 || tls->esp_tls_flags != 0) {
                ctx->tls_error = true;
            }
        }
        return ESP_OK;
    }

    if (evt->event_id == HTTP_EVENT_ON_HEADER) {
        if (evt->header_key != NULL && evt->header_value != NULL &&
            ascii_ieq(evt->header_key, "Content-Encoding") &&
            strstr(evt->header_value, "gzip") != NULL) {
            /* 已显式请求 identity，收到 gzip 说明服务端忽略该头，解析层无法处理 */
            ctx->gzip_unexpected = true;
        }
        return ESP_OK;
    }

    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) {
        return ESP_OK;
    }

    size_t room = (ctx->len < ctx->cap) ? (ctx->cap - ctx->len) : 0U;
    size_t copy = ((size_t)evt->data_len < room) ? (size_t)evt->data_len : room;
    if (copy > 0U) {
        memcpy(ctx->buf + ctx->len, evt->data, copy);
        ctx->len += copy;
    }
    if ((size_t)evt->data_len > copy) {
        ctx->truncated = true;
    }
    return ESP_OK;
}

static bool status_is_transient(int status)
{
    return status == 0 || status == 408 || status == 500 || status == 502 ||
           status == 503 || status == 504;
}

static esp_err_t perform_once(const char *body, size_t body_len,
                              ds_rx_ctx_t *ctx,
                              const char *auth_hdr,
                              int *out_status)
{
    api_cfg_t ccfg;
    api_config_get(API_SVC_CHAT, &ccfg);
    esp_http_client_config_t cfg = {
        .url = ccfg.endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = CHAT_RESPONSE_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = ds_event_handler,
        .user_data = ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");
    esp_http_client_set_header(client, "Authorization", auth_hdr);
    esp_http_client_set_post_field(client, body, (int)body_len);

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);
    *out_status = status;
    return err;
}

esp_err_t deepseek_client_post_chat(const char *request_json,
                                    size_t request_len,
                                    char *resp,
                                    size_t resp_cap,
                                    deepseek_http_result_t *result)
{
    if (resp != NULL && resp_cap > 0U) {
        resp[0] = '\0';
    }
    if (result != NULL) {
        memset(result, 0, sizeof(*result));
    }
    if (request_json == NULL || request_len == 0U || resp == NULL || resp_cap < 2U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!deepseek_client_is_configured()) {
        return ESP_ERR_INVALID_STATE;
    }

    char auth_hdr[DEEPSEEK_AUTH_HDR_MAX];
    api_cfg_t ccfg;
    api_config_get(API_SVC_CHAT, &ccfg);
    int n = snprintf(auth_hdr, sizeof(auth_hdr), "Bearer %s", ccfg.key);
    if (n <= 0 || (size_t)n >= sizeof(auth_hdr)) {
        memset(auth_hdr, 0, sizeof(auth_hdr));
        return ESP_ERR_INVALID_ARG;
    }

    ds_rx_ctx_t ctx = {
        .buf = resp,
        .cap = resp_cap - 1U,
        .len = 0U,
    };

    int status = 0;
    esp_err_t err = perform_once(request_json, request_len, &ctx, auth_hdr, &status);
    uint8_t attempts = 1U;

    if ((err != ESP_OK || status_is_transient(status)) &&
        CHAT_MAX_TRANSIENT_RETRIES > 0U) {
        /* 有界重试：仅网络错误 / 5xx / 408；401/402/429 等绝不重试 */
        ESP_LOGW(TAG, "首次请求失败（err=%s http=%d），重试 1 次",
                 esp_err_to_name(err), status);
        ctx.len = 0U;
        ctx.truncated = false;
        ctx.tls_error = false;
        ctx.gzip_unexpected = false;
        memset(resp, 0, resp_cap);
        err = perform_once(request_json, request_len, &ctx, auth_hdr, &status);
        attempts = 2U;
    }

    memset(auth_hdr, 0, sizeof(auth_hdr));
    resp[ctx.len] = '\0';

    if (result != NULL) {
        result->http_status = status;
        result->body_len = (int)ctx.len;
        result->truncated = ctx.truncated || ctx.gzip_unexpected;
        result->tls_error = ctx.tls_error;
        result->attempts = attempts;
    }

    if (err == ESP_ERR_TIMEOUT) {
        return ESP_ERR_TIMEOUT;
    }
    if (err != ESP_OK) {
        return ESP_FAIL;
    }
    if (ctx.truncated || ctx.gzip_unexpected) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}
