/*
 * DeepSeek ASR 客户端实现
 *
 * 采用 esp_http_client_open/write 流式发送 multipart，避免把 WAV 再复制一份；
 * Content-Length 由头 + WAV + 尾精确计算。响应仅数 KB，一次性读入。
 */

#include "deepseek_asr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chat_config.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"

#if defined(__has_include)
#if __has_include("deepseek_secrets.h")
#include "deepseek_secrets.h"
#include "api_config.h"
#endif
#endif

#ifndef DEEPSEEK_API_KEY
#define DEEPSEEK_API_KEY ""
#endif

static const char *TAG = "deepseek_asr";

#define ASR_URL            "https://api.deepseek.com/v1/tools/asr"
#define ASR_TIMEOUT_MS     30000
#define ASR_AUTH_MAX       256U

static bool key_is_configured(void)
{
    api_cfg_t cfg;
    api_config_get(API_SVC_ASR, &cfg);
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


static bool dns_resolve_ok(void)
{
    struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_STREAM,
    };
    struct addrinfo *res = NULL;
    int rc = getaddrinfo("api.deepseek.com", "443", &hints, &res);
    if (res != NULL) {
        freeaddrinfo(res);
    }
    return rc == 0;
}

esp_err_t deepseek_asr_transcribe(const uint8_t *wav, size_t wav_len,
                                  asr_result_t *out, asr_http_result_t *res)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (res != NULL) {
        memset(res, 0, sizeof(*res));
    }
    if (wav == NULL || wav_len < 44U || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!key_is_configured()) {
        return ESP_ERR_INVALID_STATE;
    }

    /* DNS 未就绪时快速失败，避免 TLS 层等 7 秒 */
    bool resolved = dns_resolve_ok();
    for (int i = 0; !resolved && i < 3; i++) {
        vTaskDelay(pdMS_TO_TICKS(500));
        resolved = dns_resolve_ok();
    }
    if (!resolved) {
        ESP_LOGW(TAG, "DNS 未就绪（3 次重试失败），跳过 ASR 上传");
        return ESP_ERR_NOT_FOUND;
    }

    char head[256];
    char tail[96];
    size_t head_len = asr_build_multipart_head(head, sizeof(head));
    size_t tail_len = asr_build_multipart_tail(tail, sizeof(tail));
    if (head_len == 0U || tail_len == 0U) {
        return ESP_ERR_INVALID_SIZE;
    }
    size_t total = head_len + wav_len + tail_len;

    api_cfg_t acfg;
    api_config_get(API_SVC_ASR, &acfg);
    char auth[ASR_AUTH_MAX];
    int n = snprintf(auth, sizeof(auth), "Bearer %s", acfg.key);
    if (n <= 0 || (size_t)n >= sizeof(auth)) {
        memset(auth, 0, sizeof(auth));
        return ESP_ERR_INVALID_ARG;
    }

    char content_type[128];
    snprintf(content_type, sizeof(content_type),
             "multipart/form-data; boundary=%s", ASR_BOUNDARY);

    esp_http_client_config_t cfg = {
        .url = acfg.endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = ASR_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
        .buffer_size_tx = 4096,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        memset(auth, 0, sizeof(auth));
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", auth);
    memset(auth, 0, sizeof(auth));
    esp_http_client_set_header(client, "Content-Type", content_type);
    esp_http_client_set_header(client, "Accept", "application/json");

    esp_err_t err = ESP_FAIL;
    int status = 0;

    ESP_LOGI(TAG, "ASR 上传开始: %u B", (unsigned)wav_len);

    int64_t t_open = esp_timer_get_time();
    if (esp_http_client_open(client, (int)total) != ESP_OK) {
        ESP_LOGE(TAG, "打开 ASR 上传通道失败（%.0f ms）",
                 (double)(esp_timer_get_time() - t_open) / 1000.0);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "ASR 连接建立 %.0f ms",
             (double)(esp_timer_get_time() - t_open) / 1000.0);

    bool wrote = true;
    if (esp_http_client_write(client, head, (int)head_len) != (int)head_len) {
        wrote = false;
    }
    /* 分块写入，避免单次驱动缓冲压力 */
    size_t offset = 0U;
    while (wrote && offset < wav_len) {
        size_t chunk = (wav_len - offset > 16384U) ? 16384U : (wav_len - offset);
        int w = esp_http_client_write(client, (const char *)wav + offset, (int)chunk);
        if (w != (int)chunk) {
            wrote = false;
            break;
        }
        offset += chunk;
    }
    if (wrote && esp_http_client_write(client, tail, (int)tail_len) != (int)tail_len) {
        wrote = false;
    }
    ESP_LOGI(TAG, "ASR 上传结束 %.0f ms（%u B）",
             (double)(esp_timer_get_time() - t_open) / 1000.0, (unsigned)total);

    if (wrote) {
        if (esp_http_client_fetch_headers(client) >= 0) {
            status = esp_http_client_get_status_code(client);
            ESP_LOGI(TAG, "ASR 响应头: http=%d", status);
            char *body = (char *)heap_caps_malloc(ASR_MAX_RESPONSE + 1U,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (body == NULL) {
                body = (char *)malloc(ASR_MAX_RESPONSE + 1U);
            }
            if (body != NULL) {
                int total_read = 0;
                int r = 0;
                while (total_read < (int)ASR_MAX_RESPONSE &&
                       (r = esp_http_client_read(client, body + total_read,
                                                 (int)ASR_MAX_RESPONSE - total_read)) > 0) {
                    total_read += r;
                }
                body[total_read] = '\0';

                if (status >= 200 && status < 300) {
                    if (asr_parse_response(body, (size_t)total_read, out)) {
                        err = ESP_OK;
                    } else {
                        err = ESP_ERR_INVALID_RESPONSE;
                    }
                } else {
                    err = ESP_ERR_INVALID_RESPONSE;
                }
                free(body);
            }
        } else {
            ESP_LOGE(TAG, "读取 ASR 响应头失败");
        }
    } else {
        ESP_LOGE(TAG, "上传 ASR 音频失败");
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (res != NULL) {
        res->http_status = status;
    }

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "ASR 完成: http=%d duration=%ums text_len=%u", status,
                 (unsigned)out->duration_ms, (unsigned)strlen(out->text));
    } else {
        ESP_LOGW(TAG, "ASR 失败: http=%d", status);
    }
    return err;
}
