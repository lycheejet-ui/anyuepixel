#include "deepseek_chat_stream.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "sse_parser.h"

#if defined(__has_include)
#if __has_include("deepseek_secrets.h")
#include "deepseek_secrets.h"
#include "api_config.h"
#endif
#endif

#ifndef DEEPSEEK_API_KEY
#define DEEPSEEK_API_KEY ""
#endif

static const char *TAG = "chat_stream";

#define CHAT_URL        "https://api.deepseek.com/chat/completions"
#define CHAT_TIMEOUT_MS 45000
#define AUTH_MAX        256U
#define READ_CHUNK      2048U

typedef struct {
    const chat_stream_cb_t *cb;
    void *ctx;
    char *full;
    size_t cap;
    size_t len;
    bool done;
    bool overflow;
    volatile bool *stop;
} stream_ctx_t;

static bool key_ok(void)
{
    api_cfg_t cfg;
    api_config_get(API_SVC_CHAT, &cfg);
    const char *key = cfg.key;
    size_t len = (key != NULL) ? strnlen(key, API_CFG_KEY_MAX) : 0U;
    return len >= 8U && len < 512U;
}

static void handle_event(const char *data, size_t len, void *ctx)
{
    stream_ctx_t *s = (stream_ctx_t *)ctx;
    if (s->stop != NULL && *s->stop) {
        return;
    }
    if (len >= 6U && strncmp(data, "[DONE]", 6U) == 0) {
        s->done = true;
        return;
    }

    cJSON *root = cJSON_ParseWithLength(data, len);
    if (root == NULL) {
        return;
    }
    const cJSON *choices = cJSON_GetObjectItemCaseSensitive(root, "choices");
    const cJSON *choice0 = cJSON_IsArray(choices) ? cJSON_GetArrayItem(choices, 0) : NULL;
    const cJSON *delta = cJSON_GetObjectItemCaseSensitive(choice0, "delta");
    const cJSON *content = cJSON_GetObjectItemCaseSensitive(delta, "content");
    if (cJSON_IsString(content)) {
        const char *text = cJSON_GetStringValue(content);
        size_t tlen = strlen(text);
        if (tlen > 0U) {
            size_t room = (s->len < s->cap) ? (s->cap - s->len) : 0U;
            if (tlen >= room) {
                s->overflow = true;
                tlen = (room > 0U) ? room - 1U : 0U;
            }
            if (tlen > 0U) {
                memcpy(s->full + s->len, text, tlen);
                s->len += tlen;
                s->full[s->len] = '\0';
                if (s->cb != NULL && s->cb->on_delta != NULL) {
                    s->cb->on_delta(text, tlen, s->ctx);
                }
            }
        }
    }
    cJSON_Delete(root);
}

esp_err_t deepseek_chat_stream(const char *json_body, size_t body_len,
                               const chat_stream_cb_t *cb, void *ctx,
                               volatile bool *stop,
                               char *full, size_t full_cap, size_t *full_len,
                               int *http_status)
{
    if (json_body == NULL || body_len == 0U || full == NULL || full_cap == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!key_ok()) {
        return ESP_ERR_INVALID_STATE;
    }
    full[0] = '\0';
    if (full_len != NULL) {
        *full_len = 0U;
    }
    if (http_status != NULL) {
        *http_status = 0;
    }

    api_cfg_t ccfg;
    api_config_get(API_SVC_CHAT, &ccfg);
    char auth[AUTH_MAX];
    int n = snprintf(auth, sizeof(auth), "Bearer %s", ccfg.key);
    if (n <= 0 || (size_t)n >= sizeof(auth)) {
        memset(auth, 0, sizeof(auth));
        return ESP_ERR_INVALID_ARG;
    }

    esp_http_client_config_t cfg = {
        .url = ccfg.endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = CHAT_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        memset(auth, 0, sizeof(auth));
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", auth);
    memset(auth, 0, sizeof(auth));
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Accept", "text/event-stream");

    esp_err_t err = ESP_FAIL;
    int status = 0;

    if (esp_http_client_open(client, (int)body_len) != ESP_OK) {
        ESP_LOGE(TAG, "打开 Chat 流失败");
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }
    if (esp_http_client_write(client, json_body, (int)body_len) != (int)body_len) {
        ESP_LOGE(TAG, "写入 Chat 请求失败");
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    int content_length = esp_http_client_fetch_headers(client);
    status = esp_http_client_get_status_code(client);
    if (http_status != NULL) {
        *http_status = status;
    }
    ESP_LOGI(TAG, "Chat 流响应头: http=%d len=%d", status, content_length);

    if (status < 200 || status >= 300) {
        err = ESP_ERR_INVALID_RESPONSE;
        goto cleanup;
    }

    stream_ctx_t sctx = {
        .cb = cb,
        .ctx = ctx,
        .full = full,
        .cap = full_cap,
        .stop = stop,
    };
    sse_parser_t parser;
    sse_parser_init(&parser, handle_event, &sctx);

    char *buf = (char *)malloc(READ_CHUNK);
    if (buf == NULL) {
        err = ESP_ERR_NO_MEM;
        goto cleanup;
    }

    for (;;) {
        if (stop != NULL && *stop) {
            err = ESP_ERR_INVALID_STATE;
            break;
        }
        int r = esp_http_client_read(client, buf, (int)READ_CHUNK);
        if (r < 0) {
            err = ESP_FAIL;
            break;
        }
        if (r == 0) {
            break;
        }
        sse_parser_feed(&parser, buf, (size_t)r);
        if (sctx.done) {
            err = ESP_OK;
            break;
        }
    }
    free(buf);

    if (err == ESP_OK && sctx.done) {
        if (full_len != NULL) {
            *full_len = sctx.len;
        }
        if (cb != NULL && cb->on_done != NULL) {
            cb->on_done(full, sctx.len, ctx);
        }
        ESP_LOGI(TAG, "Chat 流完成: %u chars", (unsigned)sctx.len);
    } else {
        if (err == ESP_OK) {
            err = ESP_ERR_INVALID_RESPONSE;
        }
        if (cb != NULL && cb->on_error != NULL) {
            cb->on_error(status, ctx);
        }
        ESP_LOGW(TAG, "Chat 流失败: err=%s http=%d", esp_err_to_name(err), status);
    }

cleanup:
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return err;
}
