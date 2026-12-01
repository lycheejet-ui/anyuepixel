/*
 * HTTPS API 客户端
 *
 * - 仅允许 https:// 目标，强制校验服务器证书（ESP-IDF CA bundle）。
 * - 同步交互 + 退避重试，**只能在后台任务调用**，不得在 UI 任务中直接使用。
 * - 只做传输与状态码判定，不做 JSON 解析；解析由各应用模块负责。
 */

#include "api_client.h"

#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_tls_errors.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "api_client";

#define API_CLIENT_DEFAULT_TIMEOUT_MS   8000U
#define API_CLIENT_DEFAULT_ATTEMPTS     3U
#define API_CLIENT_DEFAULT_RETRY_MS     500U
#define API_CLIENT_MAX_BACKOFF_MS       4000U
#define API_CLIENT_URL_BUILD_MAX        192

static api_client_config_t s_cfg;
static bool s_configured;
static char s_device_id[36];
static char s_auth_header[API_CLIENT_TOKEN_MAX + 12];

static void init_device_identity(void)
{
    uint8_t mac[6] = {0};
    if (esp_efuse_mac_get_default(mac) == ESP_OK) {
        snprintf(s_device_id, sizeof(s_device_id),
                 "00000000000000000000%02x%02x%02x%02x%02x%02x",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        snprintf(s_device_id, sizeof(s_device_id), "00000000000000000000000000000000");
    }
}

static void attach_gateway_headers(esp_http_client_handle_t client)
{
    if (s_device_id[0] != '\0') {
        esp_http_client_set_header(client, "X-Device-Id", s_device_id);
    }
    if (s_auth_header[0] != '\0') {
        esp_http_client_set_header(client, "Authorization", s_auth_header);
    }
}

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    bool binary_mode;
    bool truncated;
    bool tls_error;
    bool cert_error;
} resp_ctx_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    resp_ctx_t *ctx = (resp_ctx_t *)evt->user_data;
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

    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) {
        return ESP_OK;
    }

    if (ctx->binary_mode) {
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

    size_t room = (ctx->len + 1U < ctx->cap) ? (ctx->cap - ctx->len - 1U) : 0U;
    size_t copy = ((size_t)evt->data_len < room) ? (size_t)evt->data_len : room;

    if (copy > 0U) {
        memcpy(ctx->buf + ctx->len, evt->data, copy);
        ctx->len += copy;
        ctx->buf[ctx->len] = '\0';
    }
    if ((size_t)evt->data_len > copy) {
        ctx->truncated = true;
    }
    return ESP_OK;
}

static esp_err_t do_request(esp_http_client_method_t method, const char *path,
                            const char *json_body,
                            char *resp, size_t resp_size,
                            api_client_result_t *result,
                            bool *out_cert_error)
{
    char url[API_CLIENT_URL_BUILD_MAX];
    int written = snprintf(url, sizeof(url), "%s%s", s_cfg.base_url, path);
    if (written <= 0 || (size_t)written >= sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }

    resp_ctx_t ctx = {
        .buf = resp,
        .cap = resp_size,
        .len = 0,
        .truncated = false,
        .tls_error = false,
        .cert_error = false,
    };
    if (out_cert_error != NULL) {
        *out_cert_error = false;
    }
    if (resp != NULL && resp_size > 0U) {
        resp[0] = '\0';
    }

    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = method,
        .timeout_ms = (int)s_cfg.timeout_ms,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = false,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        ESP_LOGE(TAG, "创建 HTTP 客户端失败");
        return ESP_FAIL;
    }

    attach_gateway_headers(client);
    if (method == HTTP_METHOD_POST) {
        esp_http_client_set_header(client, "Content-Type", "application/json");
        if (json_body != NULL) {
            esp_http_client_set_post_field(client, json_body, (int)strlen(json_body));
        }
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;

    esp_http_client_cleanup(client);

    if (result != NULL) {
        result->http_status = status;
        result->body_len = (int)ctx.len;
        result->truncated = ctx.truncated;
        result->tls_error = ctx.tls_error;
    }
    if (out_cert_error != NULL) {
        *out_cert_error = ctx.cert_error;
    }

    if (ctx.truncated) {
        ESP_LOGW(TAG, "响应体超过 %u 字节已截断", (unsigned)resp_size);
        if (err == ESP_OK) {
            return ESP_ERR_INVALID_SIZE;
        }
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "%s 请求失败: %s", path, esp_err_to_name(err));
        return err;
    }

    ESP_LOGD(TAG, "%s -> HTTP %d, %u 字节", path, status, (unsigned)ctx.len);
    return ESP_OK;
}

/* 5xx 与 429 视为可重试；其余 4xx 属于请求本身的问题，立即失败 */
static bool status_retryable(int status)
{
    return (status == 429) || (status >= 500 && status <= 599);
}

static esp_err_t request_with_retry(esp_http_client_method_t method, const char *path,
                                    const char *json_body,
                                    char *resp, size_t resp_size,
                                    api_client_result_t *result)
{
    if (!s_configured) {
        return ESP_ERR_INVALID_STATE;
    }
    if (path == NULL || path[0] != '/') {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t max_attempts = (s_cfg.max_attempts == 0U) ? 1U : s_cfg.max_attempts;
    esp_err_t last_err = ESP_FAIL;

    for (uint8_t attempt = 1; attempt <= max_attempts; attempt++) {
        api_client_result_t local = {0};
        bool cert_error = false;
        esp_err_t err = do_request(method, path, json_body, resp, resp_size, &local, &cert_error);

        if (result != NULL) {
            *result = local;
            result->attempts = attempt;
        }

        if (err == ESP_OK && local.http_status >= 200 && local.http_status < 300) {
            return ESP_OK;
        }

        if (local.truncated || err == ESP_ERR_INVALID_SIZE) {
            ESP_LOGW(TAG, "%s 响应体超限，不再重试", path);
            return ESP_ERR_INVALID_SIZE;
        }

        if (cert_error) {
            ESP_LOGE(TAG, "%s 证书校验失败，停止重试", path);
            return (err != ESP_OK) ? err : ESP_FAIL;
        }

        if (err == ESP_OK && !status_retryable(local.http_status)) {
            ESP_LOGW(TAG, "%s 返回 HTTP %d，不再重试", path, local.http_status);
            return ESP_ERR_INVALID_RESPONSE;
        }

        last_err = (err != ESP_OK) ? err : ESP_ERR_INVALID_RESPONSE;

        if (attempt < max_attempts) {
            uint32_t delay_ms = s_cfg.retry_delay_ms * attempt;
            if (delay_ms > API_CLIENT_MAX_BACKOFF_MS) {
                delay_ms = API_CLIENT_MAX_BACKOFF_MS;
            }
            ESP_LOGW(TAG, "%s 第 %u 次尝试失败，%u ms 后重试", path,
                     (unsigned)attempt, (unsigned)delay_ms);
            vTaskDelay(pdMS_TO_TICKS(delay_ms));
        }
    }

    ESP_LOGE(TAG, "%s 在 %u 次尝试后仍失败", path, (unsigned)max_attempts);
    return last_err;
}

esp_err_t api_client_init(const api_client_config_t *cfg)
{
    init_device_identity();

    if (cfg == NULL || cfg->base_url[0] == '\0') {
        s_configured = false;
        s_cfg.base_url[0] = '\0';
        s_cfg.device_token[0] = '\0';
        s_auth_header[0] = '\0';
        ESP_LOGW(TAG, "后端地址为空，网络功能保持禁用");
        return ESP_OK;
    }

    if (strncmp(cfg->base_url, "https://", 8) != 0) {
        ESP_LOGE(TAG, "后端地址必须以 https:// 开头，已拒绝: %s", cfg->base_url);
        s_configured = false;
        return ESP_ERR_INVALID_ARG;
    }

    s_cfg = *cfg;
    if (s_cfg.device_token[0] != '\0') {
        snprintf(s_auth_header, sizeof(s_auth_header), "Bearer %s", s_cfg.device_token);
    } else {
        s_auth_header[0] = '\0';
    }
    if (s_cfg.timeout_ms == 0U) {
        s_cfg.timeout_ms = API_CLIENT_DEFAULT_TIMEOUT_MS;
    }
    if (s_cfg.max_attempts == 0U) {
        s_cfg.max_attempts = API_CLIENT_DEFAULT_ATTEMPTS;
    }
    if (s_cfg.retry_delay_ms == 0U) {
        s_cfg.retry_delay_ms = API_CLIENT_DEFAULT_RETRY_MS;
    }
    s_configured = true;

    ESP_LOGI(TAG, "API 客户端就绪：%s（超时 %u ms，最多 %u 次，鉴权=%s）",
             s_cfg.base_url, (unsigned)s_cfg.timeout_ms, (unsigned)s_cfg.max_attempts,
             (s_auth_header[0] != '\0') ? "Bearer" : "无");
    return ESP_OK;
}

bool api_client_is_configured(void)
{
    return s_configured;
}

const char *api_client_base_url(void)
{
    return s_cfg.base_url;
}

esp_err_t api_client_get(const char *path, char *resp, size_t resp_size, api_client_result_t *result)
{
    return request_with_retry(HTTP_METHOD_GET, path, NULL, resp, resp_size, result);
}

esp_err_t api_client_post(const char *path, const char *json_body,
                          char *resp, size_t resp_size, api_client_result_t *result)
{
    return request_with_retry(HTTP_METHOD_POST, path, json_body, resp, resp_size, result);
}

esp_err_t api_client_post_binary(const char *path, const char *content_type,
                                 const uint8_t *body, size_t body_len,
                                 char *resp, size_t resp_size,
                                 api_client_result_t *result)
{
    if (!s_configured) {
        return ESP_ERR_INVALID_STATE;
    }
    if (path == NULL || path[0] != '/' || content_type == NULL ||
        (body == NULL && body_len > 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    char url[API_CLIENT_URL_BUILD_MAX];
    int written = snprintf(url, sizeof(url), "%s%s", s_cfg.base_url, path);
    if (written <= 0 || (size_t)written >= sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }

    resp_ctx_t ctx = {
        .buf = resp,
        .cap = resp_size,
        .len = 0,
        .binary_mode = false,
    };
    if (resp != NULL && resp_size > 0U) {
        resp[0] = '\0';
    }

    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = false,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        return ESP_FAIL;
    }

    attach_gateway_headers(client);
    esp_http_client_set_header(client, "Content-Type", content_type);
    if (body != NULL && body_len > 0U) {
        esp_http_client_set_post_field(client, (const char *)body, (int)body_len);
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);

    if (result != NULL) {
        result->http_status = status;
        result->body_len = (int)ctx.len;
        result->attempts = 1U;
        result->truncated = ctx.truncated;
        result->tls_error = ctx.tls_error;
    }
    if (ctx.truncated && err == ESP_OK) {
        return ESP_ERR_INVALID_SIZE;
    }
    return err;
}

esp_err_t api_client_download_url(const char *https_url,
                                  uint8_t *out_buf, size_t max_bytes,
                                  size_t *out_len, api_client_result_t *result)
{
    if (out_len != NULL) {
        *out_len = 0U;
    }
    if (https_url == NULL || out_buf == NULL || max_bytes == 0U ||
        strncmp(https_url, "https://", 8) != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    resp_ctx_t ctx = {
        .buf = (char *)out_buf,
        .cap = max_bytes,
        .len = 0,
        .binary_mode = true,
    };

    esp_http_client_config_t http_cfg = {
        .url = https_url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 12000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = false,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);

    if (out_len != NULL) {
        *out_len = ctx.len;
    }
    if (result != NULL) {
        result->http_status = status;
        result->body_len = (int)ctx.len;
        result->attempts = 1U;
        result->truncated = ctx.truncated;
        result->tls_error = ctx.tls_error;
    }
    if (ctx.truncated && err == ESP_OK) {
        return ESP_ERR_INVALID_SIZE;
    }
    return err;
}
