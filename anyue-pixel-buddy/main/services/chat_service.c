/*
 * DeepSeek Chat V1 对话服务实现
 *
 * 线程模型：
 *   UI / 控制台线程 → chat_service_submit_text() → 队列 → chat_worker 任务
 *   网络与 JSON 全部在 chat_worker 内完成，UI 仅轮询快照。
 *
 * 安全：
 *   - 不打印用户文本、模型输出与 API Key；
 *   - 只打印状态名、HTTP 状态码与 token 计数。
 */

#include "chat_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chat_config.h"
#include "deepseek_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "json_util.h"
#include "wifi_manager.h"

static const char *TAG = "chat_svc";

#define CHAT_TASK_STACK 10240U
#define CHAT_TASK_PRIO  5U
#define CHAT_QUEUE_LEN  4U

typedef enum {
    CHAT_CMD_SUBMIT = 0,
    CHAT_CMD_CLEAR,
} chat_cmd_type_t;

typedef struct {
    chat_cmd_type_t type;
    char text[CHAT_MAX_USER_BYTES];
} chat_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static chat_history_t s_hist;
static chat_snapshot_t s_snap;
static volatile bool s_cancel_requested;

static void lock(void)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

static void set_state(chat_state_t state, int http_status)
{
    lock();
    s_snap.state = state;
    s_snap.http_status = http_status;
    s_snap.history_turns = (uint8_t)s_hist.count;
    s_snap.seq++;
    unlock();
}

static void set_busy(bool busy)
{
    lock();
    s_snap.busy = busy;
    s_snap.seq++;
    unlock();
}

bool chat_service_is_configured(void)
{
    return deepseek_client_is_configured();
}

static void run_chat_turn(const char *user_text)
{
    set_busy(true);

    if (!deepseek_client_is_configured()) {
        set_state(CHAT_STATE_NOT_CONFIGURED, 0);
        set_busy(false);
        return;
    }

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        set_state(CHAT_STATE_WAITING_FOR_WIFI, 0);
        set_busy(false);
        return;
    }

    char *request = (char *)heap_caps_malloc(CHAT_MAX_REQUEST_BYTES,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (request == NULL) {
        request = (char *)malloc(CHAT_MAX_REQUEST_BYTES);
    }
    char *response = (char *)heap_caps_malloc(CHAT_MAX_RESPONSE_BYTES,
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (response == NULL) {
        response = (char *)malloc(CHAT_MAX_RESPONSE_BYTES);
    }
    if (request == NULL || response == NULL) {
        free(request);
        free(response);
        ESP_LOGE(TAG, "请求/响应缓冲分配失败");
        set_state(CHAT_STATE_ERROR, 0);
        set_busy(false);
        return;
    }

    size_t req_len = 0U;
    if (!chat_build_request_json(&s_hist, user_text, request, CHAT_MAX_REQUEST_BYTES, &req_len)) {
        free(request);
        free(response);
        ESP_LOGW(TAG, "请求组装失败（文本过长或内存不足）");
        set_state(CHAT_STATE_ERROR, 0);
        set_busy(false);
        return;
    }

    set_state(CHAT_STATE_CONNECTING, 0);
    if (s_cancel_requested) {
        free(request);
        free(response);
        set_state(CHAT_STATE_CANCELLED, 0);
        set_busy(false);
        return;
    }

    set_state(CHAT_STATE_THINKING, 0);

    deepseek_http_result_t http = {0};
    esp_err_t err = deepseek_client_post_chat(request, req_len, response,
                                              CHAT_MAX_RESPONSE_BYTES, &http);
    free(request);
    request = NULL;

    if (s_cancel_requested) {
        free(response);
        set_state(CHAT_STATE_CANCELLED, 0);
        set_busy(false);
        return;
    }

    chat_result_t parsed = {0};
    bool ok = false;

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "传输失败: err=%s http=%d attempts=%u",
                 esp_err_to_name(err), http.http_status, (unsigned)http.attempts);
        if (http.http_status >= 200 && http.http_status < 300) {
            /* 2xx 但传输/解码失败（截断、gzip、超时）不得当成成功 */
            parsed.state = CHAT_STATE_PARSE_ERROR;
        } else {
            parsed.state = (http.http_status > 0)
                               ? chat_state_from_http(http.http_status, response,
                                                      (size_t)http.body_len)
                               : CHAT_STATE_ERROR;
        }
    } else if (http.http_status < 200 || http.http_status >= 300) {
        parsed.state = chat_state_from_http(http.http_status, response,
                                            (size_t)http.body_len);
        ESP_LOGW(TAG, "上游返回 HTTP %d → %s", http.http_status,
                 chat_state_name(parsed.state));
    } else {
        ok = chat_parse_response(response, (size_t)http.body_len, &parsed);
        if (!ok) {
            ESP_LOGW(TAG, "响应解析失败: %s", chat_state_name(parsed.state));
        }
    }
    free(response);
    response = NULL;

    if (ok) {
        if (!chat_history_append_ex(&s_hist, user_text, parsed.screen_summary,
                                    parsed.full_answer)) {
            ESP_LOGW(TAG, "上下文追加失败，本轮不进入历史");
        }
        lock();
        snprintf(s_snap.screen_summary, sizeof(s_snap.screen_summary), "%s",
                 parsed.screen_summary);
        snprintf(s_snap.full_answer, sizeof(s_snap.full_answer), "%s",
                 parsed.full_answer);
        snprintf(s_snap.last_summary, sizeof(s_snap.last_summary), "%s",
                 parsed.screen_summary);
        s_snap.last_usage = parsed.usage;
        s_snap.total_usage.prompt_tokens += parsed.usage.prompt_tokens;
        s_snap.total_usage.completion_tokens += parsed.usage.completion_tokens;
        s_snap.total_usage.total_tokens += parsed.usage.total_tokens;
        s_snap.history_turns = (uint8_t)s_hist.count;
        s_snap.state = CHAT_STATE_SUCCESS;
        s_snap.http_status = http.http_status;
        s_snap.seq++;
        unlock();

        ESP_LOGI(TAG, "回答完成: tokens=%u/%u/%u history=%u",
                 (unsigned)parsed.usage.prompt_tokens,
                 (unsigned)parsed.usage.completion_tokens,
                 (unsigned)parsed.usage.total_tokens,
                 (unsigned)s_hist.count);
    } else {
        /* 失败不清空上一次成功摘要与 full_answer */
        set_state(parsed.state, http.http_status);
    }

    set_busy(false);
}

static void chat_worker(void *arg)
{
    (void)arg;
    chat_cmd_t cmd;

    for (;;) {
        if (xQueueReceive(s_queue, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (cmd.type == CHAT_CMD_SUBMIT) {
            run_chat_turn(cmd.text);
        } else if (cmd.type == CHAT_CMD_CLEAR) {
            lock();
            chat_history_clear(&s_hist);
            if (!s_snap.busy && s_snap.state != CHAT_STATE_SUCCESS) {
                s_snap.state = CHAT_STATE_IDLE;
            }
            s_snap.history_turns = 0U;
            s_snap.seq++;
            unlock();
        }
    }
}

esp_err_t chat_service_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(CHAT_QUEUE_LEN, sizeof(chat_cmd_t));
    if (s_lock == NULL || s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    chat_history_init(&s_hist);
    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.state = CHAT_STATE_IDLE;
    s_snap.seq = 1U;

    if (xTaskCreate(chat_worker, "chat_svc", CHAT_TASK_STACK,
                    NULL, CHAT_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "DeepSeek Chat V1 已启动（model=%s, 上限 %u 轮, configured=%d）",
             CHAT_MODEL, (unsigned)CHAT_HISTORY_TURNS,
             deepseek_client_is_configured() ? 1 : 0);
    return ESP_OK;
}

esp_err_t chat_service_submit_text(const char *text)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (text == NULL || text[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    size_t len = strlen(text);
    if (len >= CHAT_MAX_USER_BYTES) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!json_util_is_valid_utf8(text, len)) {
        return ESP_ERR_INVALID_ARG;
    }

    lock();
    if (s_snap.busy) {
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    s_snap.busy = true;
    s_snap.seq++;
    s_cancel_requested = false;
    unlock();

    chat_cmd_t cmd = {0};
    cmd.type = CHAT_CMD_SUBMIT;
    memcpy(cmd.text, text, len + 1U);

    if (xQueueSend(s_queue, &cmd, 0) != pdTRUE) {
        lock();
        s_snap.busy = false;
        s_snap.seq++;
        unlock();
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void chat_service_cancel(void)
{
    if (!s_ready) {
        return;
    }
    s_cancel_requested = true;
    (void)xQueueReset(s_queue);

    lock();
    /* 仅在确有在途请求时进入 CANCELLED，避免离开页面把空闲态改成“已取消” */
    if (s_snap.busy) {
        s_snap.state = CHAT_STATE_CANCELLED;
        s_snap.seq++;
    }
    unlock();
}

void chat_service_clear_conversation(void)
{
    if (!s_ready) {
        return;
    }
    chat_cmd_t cmd = {0};
    cmd.type = CHAT_CMD_CLEAR;
    (void)xQueueSend(s_queue, &cmd, 0);
}

/* ---------------- 流式语音路径 ---------------- */

typedef struct {
    const chat_stream_cb_t *user;
    void *user_ctx;
    char partial[CHAT_MAX_FULL_ANSWER_BYTES];
    size_t len;
} chat_stream_wrap_t;

static void copy_first_chars(const char *src, char *dst, size_t cap, size_t max_chars)
{
    size_t out = 0U;
    size_t chars = 0U;
    const char *p = src;
    while (*p != '\0' && chars < max_chars && out + 1U < cap) {
        unsigned char c = (unsigned char)*p;
        size_t seq = 1U;
        if ((c & 0x80U) == 0U) {
            seq = 1U;
        } else if ((c & 0xE0U) == 0xC0U) {
            seq = 2U;
        } else if ((c & 0xF0U) == 0xE0U) {
            seq = 3U;
        } else if ((c & 0xF8U) == 0xF0U) {
            seq = 4U;
        }
        if (out + seq >= cap) {
            break;
        }
        memcpy(dst + out, p, seq);
        out += seq;
        p += seq;
        chars++;
    }
    dst[out] = '\0';
}

static void derive_summary(const char *text, char *out, size_t cap)
{
    size_t end = 0U;
    size_t bytes = strlen(text);
    for (size_t i = 0U; i < bytes; i++) {
        if (strncmp(text + i, "。", 3U) == 0 || strncmp(text + i, "！", 3U) == 0 ||
            strncmp(text + i, "？", 3U) == 0 || text[i] == '!' || text[i] == '?' ||
            text[i] == '.') {
            end = i + ((text[i] == '!' || text[i] == '?' || text[i] == '.') ? 1U : 3U);
            break;
        }
    }
    if (end == 0U || end > 160U) {
        end = bytes;
    }
    char tmp[CHAT_MAX_SUMMARY_BYTES];
    size_t n = (end < sizeof(tmp)) ? end : sizeof(tmp) - 1U;
    memcpy(tmp, text, n);
    tmp[n] = '\0';
    copy_first_chars(tmp, out, cap, 40U);
}

static void stream_delta_cb(const char *text, size_t len, void *ctx)
{
    chat_stream_wrap_t *w = (chat_stream_wrap_t *)ctx;
    if (w == NULL) {
        return;
    }
    size_t room = sizeof(w->partial) - w->len - 1U;
    if (len > room) {
        len = room;
    }
    if (len > 0U) {
        memcpy(w->partial + w->len, text, len);
        w->len += len;
        w->partial[w->len] = '\0';
    }

    char summary[CHAT_MAX_SUMMARY_BYTES];
    derive_summary(w->partial, summary, sizeof(summary));

    lock();
    s_snap.state = CHAT_STATE_THINKING;
    snprintf(s_snap.screen_summary, sizeof(s_snap.screen_summary), "%s", summary);
    s_snap.seq++;
    unlock();

    if (w->user != NULL && w->user->on_delta != NULL) {
        w->user->on_delta(text, len, w->user_ctx);
    }
}

esp_err_t chat_service_send_streaming(const char *text, const chat_stream_cb_t *cb,
                                      void *ctx, volatile bool *stop)
{
    if (!s_ready || text == NULL || text[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (!deepseek_client_is_configured()) {
        return ESP_ERR_INVALID_STATE;
    }

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        return ESP_ERR_INVALID_STATE;
    }

    lock();
    if (s_snap.busy) {
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    s_snap.busy = true;
    s_snap.state = CHAT_STATE_CONNECTING;
    s_snap.seq++;
    unlock();

    char *request = (char *)heap_caps_malloc(CHAT_MAX_REQUEST_BYTES,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (request == NULL) {
        request = (char *)malloc(CHAT_MAX_REQUEST_BYTES);
    }
    if (request == NULL) {
        lock();
        s_snap.busy = false;
        s_snap.state = CHAT_STATE_ERROR;
        s_snap.seq++;
        unlock();
        return ESP_ERR_NO_MEM;
    }

    char sysbuf[2560];
    int sysn = snprintf(sysbuf, sizeof(sysbuf), "%s\n\n%s",
                        k_chat_voice_stream_prompt, chat_language_directive());
    size_t req_len = 0U;
    lock();
    bool built = sysn > 0 && (size_t)sysn < sizeof(sysbuf) &&
                 chat_build_stream_request_json(&s_hist, text, sysbuf, 512U,
                                                request, CHAT_MAX_REQUEST_BYTES, &req_len);
    unlock();
    if (!built) {
        free(request);
        lock();
        s_snap.busy = false;
        s_snap.state = CHAT_STATE_ERROR;
        s_snap.seq++;
        unlock();
        return ESP_ERR_INVALID_SIZE;
    }

    chat_stream_wrap_t wrap = { .user = cb, .user_ctx = ctx };
    chat_stream_cb_t cbs = { .on_delta = stream_delta_cb };

    char full[CHAT_MAX_FULL_ANSWER_BYTES];
    size_t full_len = 0U;
    int http_status = 0;

    esp_err_t err = deepseek_chat_stream(request, req_len, &cbs, &wrap, stop,
                                         full, sizeof(full), &full_len, &http_status);
    free(request);

    bool cancelled = (stop != NULL && *stop);
    if (err == ESP_OK && full_len > 0U && !cancelled) {
        char summary[CHAT_MAX_SUMMARY_BYTES];
        derive_summary(full, summary, sizeof(summary));
        if (!chat_history_append_ex(&s_hist, text, summary, full)) {
            ESP_LOGW(TAG, "流式上下文追加失败");
        }

        lock();
        snprintf(s_snap.screen_summary, sizeof(s_snap.screen_summary), "%s", summary);
        snprintf(s_snap.full_answer, sizeof(s_snap.full_answer), "%s", full);
        snprintf(s_snap.last_summary, sizeof(s_snap.last_summary), "%s", summary);
        s_snap.history_turns = (uint8_t)s_hist.count;
        s_snap.state = CHAT_STATE_SUCCESS;
        s_snap.http_status = http_status;
        s_snap.busy = false;
        s_snap.seq++;
        unlock();

        ESP_LOGI(TAG, "流式回答完成: %u chars history=%u", (unsigned)full_len,
                 (unsigned)s_hist.count);
        if (cb != NULL && cb->on_done != NULL) {
            cb->on_done(full, full_len, ctx);
        }
        return ESP_OK;
    }

    lock();
    s_snap.busy = false;
    s_snap.state = cancelled ? CHAT_STATE_CANCELLED : CHAT_STATE_ERROR;
    s_snap.http_status = http_status;
    s_snap.seq++;
    unlock();

    if (cb != NULL && cb->on_error != NULL) {
        cb->on_error(http_status, ctx);
    }
    return cancelled ? ESP_ERR_INVALID_STATE : ESP_FAIL;
}

void chat_service_get_snapshot(chat_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        memset(out, 0, sizeof(*out));
        out->state = CHAT_STATE_IDLE;
        return;
    }
    lock();
    *out = s_snap;
    unlock();
}
