/*
 * DeepSeek TTS 客户端实现
 *
 * - 请求 JSON 一次写入，响应按块读取并实时重采样为 16 kHz；
 * - 以 Content-Length 与实际读取字节校验完整性，缺 Length 时用
 *   esp_http_client_is_complete_data_received 判定；
 * - 任何中断/截断都不返回部分音频。
 */

#include "deepseek_tts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "pcm_resample.h"

#if defined(__has_include)
#if __has_include("deepseek_secrets.h")
#include "deepseek_secrets.h"
#include "api_config.h"
#endif
#endif

#ifndef DEEPSEEK_API_KEY
#define DEEPSEEK_API_KEY ""
#endif

static const char *TAG = "deepseek_tts";

#define TTS_URL             "https://api.deepseek.com/v1/tools/tts"
#define TTS_TIMEOUT_MS      45000
#define TTS_AUTH_MAX        256U
#define TTS_READ_CHUNK      4096U
#define TTS_MAX_OUT_SAMPLES (16000U * 60U) /* 60 s @16 kHz */

typedef struct {
    char content_type[80];
    bool has_content_type;
} tts_rx_ctx_t;

static bool key_is_configured(void)
{
    api_cfg_t cfg;
    api_config_get(API_SVC_TTS, &cfg);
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

static esp_err_t tts_event_handler(esp_http_client_event_t *evt)
{
    tts_rx_ctx_t *ctx = (tts_rx_ctx_t *)evt->user_data;
    if (ctx == NULL) {
        return ESP_OK;
    }
    if (evt->event_id == HTTP_EVENT_ON_HEADER &&
        evt->header_key != NULL && evt->header_value != NULL) {
        if (strcasecmp(evt->header_key, "Content-Type") == 0) {
            snprintf(ctx->content_type, sizeof(ctx->content_type), "%s", evt->header_value);
            ctx->has_content_type = true;
        }
    }
    return ESP_OK;
}

esp_err_t deepseek_tts_synthesize(const char *text, const char *voice_id,
                                  int16_t **out_pcm, size_t *out_samples,
                                  volatile bool *stop_flag,
                                  tts_http_result_t *res)
{
    if (out_pcm != NULL) {
        *out_pcm = NULL;
    }
    if (out_samples != NULL) {
        *out_samples = 0U;
    }
    if (res != NULL) {
        memset(res, 0, sizeof(*res));
    }
    if (text == NULL || text[0] == '\0' || out_pcm == NULL || out_samples == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!key_is_configured()) {
        return ESP_ERR_INVALID_STATE;
    }

    char *json = (char *)heap_caps_malloc(TTS_MAX_JSON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (json == NULL) {
        json = (char *)malloc(TTS_MAX_JSON_BYTES);
    }
    if (json == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t json_len = 0U;
    if (!tts_build_request_json(text, voice_id, json, TTS_MAX_JSON_BYTES, &json_len)) {
        free(json);
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_LOGI(TAG, "TTS 请求开始: text_len=%u voice=%s", (unsigned)strlen(text),
             (voice_id != NULL) ? voice_id : TTS_DEFAULT_VOICE);

    int16_t *pcm = (int16_t *)heap_caps_malloc(TTS_MAX_OUT_SAMPLES * sizeof(int16_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (pcm == NULL) {
        pcm = (int16_t *)malloc(TTS_MAX_OUT_SAMPLES * sizeof(int16_t));
    }
    uint8_t *chunk = (uint8_t *)heap_caps_malloc(TTS_READ_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (chunk == NULL) {
        chunk = (uint8_t *)malloc(TTS_READ_CHUNK);
    }
    if (pcm == NULL || chunk == NULL) {
        free(json);
        free(pcm);
        free(chunk);
        return ESP_ERR_NO_MEM;
    }

    api_cfg_t tcfg;
    api_config_get(API_SVC_TTS, &tcfg);
    char auth[TTS_AUTH_MAX];
    int n = snprintf(auth, sizeof(auth), "Bearer %s", tcfg.key);
    if (n <= 0 || (size_t)n >= sizeof(auth)) {
        memset(auth, 0, sizeof(auth));
        free(json);
        free(pcm);
        free(chunk);
        return ESP_ERR_INVALID_ARG;
    }

    tts_rx_ctx_t ctx = {0};
    esp_http_client_config_t cfg = {
        .url = tcfg.endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = TTS_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = tts_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
        .buffer_size_tx = 4096,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        memset(auth, 0, sizeof(auth));
        free(json);
        free(pcm);
        free(chunk);
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", auth);
    memset(auth, 0, sizeof(auth));
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Accept", "audio/pcm");

    esp_err_t err = ESP_FAIL;
    int status = 0;
    size_t received = 0U;
    size_t produced = 0U;
    pcm_rs_t rs;
    pcm_rs_init(&rs);

    if (esp_http_client_open(client, (int)json_len) != ESP_OK) {
        ESP_LOGE(TAG, "打开 TTS 通道失败");
        esp_http_client_cleanup(client);
        free(json);
        free(pcm);
        free(chunk);
        return ESP_FAIL;
    }
    if (esp_http_client_write(client, json, (int)json_len) != (int)json_len) {
        ESP_LOGE(TAG, "写入 TTS 请求失败");
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        free(json);
        free(pcm);
        free(chunk);
        return ESP_FAIL;
    }
    free(json);

    int content_length = esp_http_client_fetch_headers(client);
    status = esp_http_client_get_status_code(client);
    if (res != NULL) {
        res->http_status = status;
    }
    ESP_LOGI(TAG, "TTS 响应头: http=%d len=%d ct=%s", status, content_length,
             ctx.has_content_type ? ctx.content_type : "(none)");

    if (status < 200 || status >= 300) {
        ESP_LOGW(TAG, "TTS HTTP %d", status);
        err = ESP_ERR_INVALID_RESPONSE;
        goto cleanup;
    }
    if (ctx.has_content_type && !tts_content_type_is_pcm(ctx.content_type)) {
        ESP_LOGW(TAG, "TTS Content-Type 非 PCM: %s", ctx.content_type);
        if (res != NULL) {
            res->bad_content_type = true;
        }
        err = ESP_ERR_INVALID_RESPONSE;
        goto cleanup;
    }

    for (;;) {
        if (stop_flag != NULL && *stop_flag) {
            err = ESP_ERR_INVALID_STATE;
            goto cleanup;
        }
        int r = esp_http_client_read(client, (char *)chunk, (int)TTS_READ_CHUNK);
        if (r < 0) {
            err = ESP_FAIL;
            goto cleanup;
        }
        if (r == 0) {
            break;
        }
        received += (size_t)r;

        size_t samples = (size_t)r / sizeof(int16_t);
        if (samples == 0U) {
            continue;
        }
        size_t room = TTS_MAX_OUT_SAMPLES - produced;
        size_t got = pcm_rs_24k_to_16k(&rs, (const int16_t *)(const void *)chunk,
                                       samples, pcm + produced, room);
        produced += got;
        if (produced >= TTS_MAX_OUT_SAMPLES) {
            ESP_LOGW(TAG, "TTS 音频超过 %u 样本上限，截断", (unsigned)TTS_MAX_OUT_SAMPLES);
            err = ESP_ERR_INVALID_SIZE;
            goto cleanup;
        }
    }

    /*
     * chunked 响应时 fetch_headers 返回 0（并非 -1），不能当作真实长度；
     * 仅当明确大于 0 时才做字节数比对，否则以 HTTP 客户端完成标志为准。
     */
    if (content_length > 0 && received != (size_t)content_length) {
        ESP_LOGW(TAG, "TTS 响应不完整: %u/%d", (unsigned)received, content_length);
        if (res != NULL) {
            res->truncated = true;
        }
        err = ESP_ERR_INVALID_SIZE;
        goto cleanup;
    }
    bool complete = esp_http_client_is_complete_data_received(client);
    ESP_LOGI(TAG, "TTS 读取结束: received=%u produced=%u complete=%d",
             (unsigned)received, (unsigned)produced, complete ? 1 : 0);
    if (!complete) {
        ESP_LOGW(TAG, "TTS 响应未正常结束: received=%u produced=%u", (unsigned)received,
                 (unsigned)produced);
        if (res != NULL) {
            res->truncated = true;
        }
        err = ESP_ERR_INVALID_SIZE;
        goto cleanup;
    }

    err = ESP_OK;

cleanup:
    if (res != NULL) {
        res->pcm_bytes_received = received;
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    free(chunk);

    if (err != ESP_OK || produced == 0U) {
        free(pcm);
        return (err == ESP_OK) ? ESP_ERR_INVALID_SIZE : err;
    }

    *out_pcm = pcm;
    *out_samples = produced;
    ESP_LOGI(TAG, "TTS 完成: %u B @24k -> %u samples @16k",
             (unsigned)received, (unsigned)produced);
    return ESP_OK;
}

esp_err_t deepseek_tts_stream(const char *text, const char *voice_id,
                              tts_pcm_sink_t sink, void *sink_ctx,
                              volatile bool *stop_flag, tts_http_result_t *res)
{
    if (res != NULL) {
        memset(res, 0, sizeof(*res));
    }
    if (text == NULL || text[0] == '\0' || sink == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!key_is_configured()) {
        return ESP_ERR_INVALID_STATE;
    }

    char *json = (char *)heap_caps_malloc(TTS_MAX_JSON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (json == NULL) {
        json = (char *)malloc(TTS_MAX_JSON_BYTES);
    }
    if (json == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t json_len = 0U;
    if (!tts_build_request_json(text, voice_id, json, TTS_MAX_JSON_BYTES, &json_len)) {
        free(json);
        return ESP_ERR_INVALID_SIZE;
    }

    api_cfg_t tcfg;
    api_config_get(API_SVC_TTS, &tcfg);
    char auth[TTS_AUTH_MAX];
    int n = snprintf(auth, sizeof(auth), "Bearer %s", tcfg.key);
    if (n <= 0 || (size_t)n >= sizeof(auth)) {
        memset(auth, 0, sizeof(auth));
        free(json);
        return ESP_ERR_INVALID_ARG;
    }

    tts_rx_ctx_t ctx = {0};
    esp_http_client_config_t cfg = {
        .url = tcfg.endpoint,
        .method = HTTP_METHOD_POST,
        .timeout_ms = TTS_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = tts_event_handler,
        .user_data = &ctx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,
        .buffer_size_tx = 4096,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        memset(auth, 0, sizeof(auth));
        free(json);
        return ESP_FAIL;
    }
    esp_http_client_set_header(client, "Authorization", auth);
    memset(auth, 0, sizeof(auth));
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Accept", "audio/pcm");

    uint8_t *chunk = (uint8_t *)heap_caps_malloc(TTS_READ_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (chunk == NULL) {
        chunk = (uint8_t *)malloc(TTS_READ_CHUNK);
    }
    if (chunk == NULL) {
        esp_http_client_cleanup(client);
        free(json);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_FAIL;
    int status = 0;
    size_t received = 0U;
    size_t produced_total = 0U;
    int64_t t_start = esp_timer_get_time();
    bool first_audio_logged = false;
    pcm_rs_t rs;
    pcm_rs_init(&rs);
    /* 8 KB 栈缓冲会压垮调用任务栈，改放 PSRAM */
    int16_t *out = (int16_t *)heap_caps_malloc(2048U * sizeof(int16_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (out == NULL) {
        out = (int16_t *)malloc(2048U * sizeof(int16_t));
    }
    if (out == NULL) {
        esp_http_client_cleanup(client);
        free(chunk);
        free(json);
        return ESP_ERR_NO_MEM;
    }

    if (esp_http_client_open(client, (int)json_len) != ESP_OK) {
        err = ESP_FAIL;
        goto stream_cleanup;
    }
    if (esp_http_client_write(client, json, (int)json_len) != (int)json_len) {
        err = ESP_FAIL;
        goto stream_cleanup;
    }
    free(json);
    json = NULL;

    int content_length = esp_http_client_fetch_headers(client);
    status = esp_http_client_get_status_code(client);
    if (res != NULL) {
        res->http_status = status;
    }
    ESP_LOGI(TAG, "TTS 流响应头: http=%d len=%d ct=%s", status, content_length,
             ctx.has_content_type ? ctx.content_type : "(none)");
    if (status < 200 || status >= 300) {
        err = ESP_ERR_INVALID_RESPONSE;
        goto stream_cleanup;
    }
    if (ctx.has_content_type && !tts_content_type_is_pcm(ctx.content_type)) {
        if (res != NULL) {
            res->bad_content_type = true;
        }
        err = ESP_ERR_INVALID_RESPONSE;
        goto stream_cleanup;
    }

    for (;;) {
        if (stop_flag != NULL && *stop_flag) {
            err = ESP_ERR_INVALID_STATE;
            goto stream_cleanup;
        }
        int r = esp_http_client_read(client, (char *)chunk, (int)TTS_READ_CHUNK);
        if (r < 0) {
            err = ESP_FAIL;
            goto stream_cleanup;
        }
        if (r == 0) {
            break;
        }
        received += (size_t)r;
        if (!first_audio_logged) {
            first_audio_logged = true;
            ESP_LOGI(TAG, "TTS 首音频 %.0f ms",
                     (double)(esp_timer_get_time() - t_start) / 1000.0);
        }
        size_t samples = (size_t)r / sizeof(int16_t);
        if (samples == 0U) {
            continue;
        }
        size_t got = pcm_rs_24k_to_16k(&rs, (const int16_t *)(const void *)chunk,
                                       samples, out, 2048U);
        if (got > 0U) {
            produced_total += got;
            esp_err_t sink_err = sink(out, got, sink_ctx);
            if (sink_err != ESP_OK) {
                err = sink_err;
                goto stream_cleanup;
            }
        }
    }

    if (content_length > 0 && received != (size_t)content_length) {
        if (res != NULL) {
            res->truncated = true;
        }
        err = ESP_ERR_INVALID_SIZE;
        goto stream_cleanup;
    }
    if (!esp_http_client_is_complete_data_received(client)) {
        if (res != NULL) {
            res->truncated = true;
        }
        err = ESP_ERR_INVALID_SIZE;
        goto stream_cleanup;
    }
    err = (produced_total > 0U) ? ESP_OK : ESP_ERR_INVALID_SIZE;

stream_cleanup:
    if (res != NULL) {
        res->pcm_bytes_received = received;
    }
    if (json != NULL) {
        free(json);
    }
    free(chunk);
    free(out);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return err;
}
