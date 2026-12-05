#include "voice_pipeline.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asr_protocol.h"
#include "board_audio.h"
#include "chat_protocol.h"
#include "chat_service.h"
#include "deepseek_asr.h"
#include "deepseek_tts.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pcm_resample.h"
#include "pcm_ring.h"
#include "tts_protocol.h"
#include "voice_logic.h"
#include "wifi_manager.h"

static const char *TAG = "voice_pipe";

#define VP_TASK_STACK        16384U
#define VP_TASK_PRIO         5U
#define VP_QUEUE_LEN         4U
#define VP_MAX_RECORD_SEC    15U
#define VP_MIN_RECORD_MS     350U
#define VP_SUCCESS_HOLD_US   (10LL * 1000000LL)
#define VP_ERROR_HOLD_US     (5LL * 1000000LL)
#define VP_CHAT_TIMEOUT_US   (55LL * 1000000LL)

typedef enum {
    VP_CMD_START = 0,
    VP_CMD_STOP,
} vp_cmd_t;

typedef struct {
    vp_cmd_t type;
    uint32_t gen;
} vp_msg_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static voice_snapshot_t s_snap;
static int64_t s_state_entered_us;

static volatile bool s_rec_stop;
static volatile bool s_play_stop;
static volatile bool s_cancel;
static volatile uint16_t s_live_rms;
static volatile uint32_t s_gen;

/* 最近一次交互的阶段时间线，便于定位卡点 */
typedef enum {
    VP_TR_REC_START = 0,
    VP_TR_REC_DONE,
    VP_TR_ASR_START,
    VP_TR_ASR_DONE,
    VP_TR_CHAT_START,
    VP_TR_CHAT_DONE,
    VP_TR_TTS_START,
    VP_TR_TTS_DONE,
    VP_TR_PLAY_START,
    VP_TR_PLAY_DONE,
    VP_TR_ERROR,
    VP_TR_CANCEL,
    VP_TR_COUNT,
} vp_trace_stage_t;

typedef struct {
    uint32_t ms;
    uint8_t stage;
    int32_t detail;
} vp_trace_item_t;

#define VP_TRACE_N 24U
static vp_trace_item_t s_trace[VP_TRACE_N];
static size_t s_trace_pos;
static size_t s_trace_count;
static portMUX_TYPE s_trace_mux = portMUX_INITIALIZER_UNLOCKED;

static const char *const k_trace_names[VP_TR_COUNT] = {
    "REC_START", "REC_DONE", "ASR_START", "ASR_DONE", "CHAT_START",
    "CHAT_DONE", "TTS_START", "TTS_DONE", "PLAY_START", "PLAY_DONE",
    "ERROR", "CANCEL",
};

static void trace_add(vp_trace_stage_t stage, int32_t detail)
{
    taskENTER_CRITICAL(&s_trace_mux);
    s_trace[s_trace_pos].ms = (uint32_t)(esp_timer_get_time() / 1000);
    s_trace[s_trace_pos].stage = (uint8_t)stage;
    s_trace[s_trace_pos].detail = detail;
    s_trace_pos = (s_trace_pos + 1U) % VP_TRACE_N;
    if (s_trace_count < VP_TRACE_N) {
        s_trace_count++;
    }
    taskEXIT_CRITICAL(&s_trace_mux);
}

void voice_pipeline_dump_trace(void)
{
    vp_trace_item_t copy[VP_TRACE_N];
    size_t count;
    size_t start;

    taskENTER_CRITICAL(&s_trace_mux);
    count = s_trace_count;
    start = (s_trace_pos + VP_TRACE_N - count) % VP_TRACE_N;
    for (size_t i = 0; i < count; i++) {
        copy[i] = s_trace[(start + i) % VP_TRACE_N];
    }
    taskEXIT_CRITICAL(&s_trace_mux);

    printf("voice trace (%u events):\n", (unsigned)count);
    for (size_t i = 0; i < count; i++) {
        const char *name = (copy[i].stage < VP_TR_COUNT) ? k_trace_names[copy[i].stage] : "?";
        printf("  %8ums  %-11s %d\n", (unsigned)copy[i].ms, name, (int)copy[i].detail);
    }
}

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

static void set_state(voice_state_t state, voice_err_t err,
                      const char *title, const char *summary)
{
    lock();
    s_snap.state = state;
    s_snap.err = err;
    s_snap.tts_failed = (err == VOICE_ERR_TTS_UNAVAILABLE);
    if (title != NULL) {
        snprintf(s_snap.display_title, sizeof(s_snap.display_title), "%s", title);
    }
    if (summary != NULL) {
        snprintf(s_snap.display_summary, sizeof(s_snap.display_summary), "%s", summary);
    }
    s_snap.has_pending_action = false;
    s_snap.state_seq++;
    s_state_entered_us = esp_timer_get_time();
    unlock();
}

static void enter_error(voice_err_t err)
{
    trace_add(VP_TR_ERROR, (int32_t)err);
    set_state(VOICE_STATE_ERROR, err, voice_friendly_error_text(err), "按住重试");
}

static void *psram_alloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return (p != NULL) ? p : malloc(size);
}

/* ---------------- 流式回答 + 边收边播 ---------------- */

static pcm_ring_t s_ring;
static SemaphoreHandle_t s_play_done;
static char s_play_summary[CHAT_MAX_SUMMARY_BYTES];

static esp_err_t ring_sink(const int16_t *pcm, size_t samples, void *ctx)
{
    (void)ctx;
    size_t bytes = samples * sizeof(int16_t);
    size_t written = pcm_ring_write(&s_ring, pcm, bytes, &s_cancel, pdMS_TO_TICKS(1000));
    return (written == bytes) ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void playback_task(void *arg)
{
    (void)arg;
    const size_t prebuffer_bytes = 9600U; /* 300 ms @16k/16bit */
    while (!pcm_ring_is_eof(&s_ring) && pcm_ring_used(&s_ring) < prebuffer_bytes) {
        if (s_cancel || s_play_stop) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (s_cancel || s_play_stop) {
        xSemaphoreGive(s_play_done);
        vTaskDelete(NULL);
        return;
    }
    if (board_audio_play_stream_begin() != ESP_OK) {
        xSemaphoreGive(s_play_done);
        vTaskDelete(NULL);
        return;
    }

    int16_t buf[512];
    bool started = false;
    for (;;) {
        if (s_cancel || s_play_stop) {
            break;
        }
        size_t got = pcm_ring_read(&s_ring, buf, sizeof(buf), pdMS_TO_TICKS(200));
        if (got == 0U) {
            if (pcm_ring_is_eof(&s_ring) && pcm_ring_used(&s_ring) == 0U) {
                break;
            }
            continue;
        }
        if (!started) {
            started = true;
            trace_add(VP_TR_PLAY_START, (int32_t)got);
            set_state(VOICE_STATE_SPEAKING, VOICE_ERR_NONE, "笑虾虾", s_play_summary);
        }
        if (board_audio_play_stream_write(buf, got / sizeof(int16_t), &s_play_stop) != ESP_OK) {
            break;
        }
    }
    board_audio_play_stream_end();
    trace_add(VP_TR_PLAY_DONE, started ? 0 : -1);
    xSemaphoreGive(s_play_done);
    vTaskDelete(NULL);
}

static void chat_delta_cb(const char *text, size_t len, void *ctx)
{
    (void)text;
    (void)len;
    (void)ctx;
    chat_snapshot_t cs;
    chat_service_get_snapshot(&cs);
    if (cs.screen_summary[0] != '\0') {
        set_state(VOICE_STATE_THINKING, VOICE_ERR_NONE, "正在回答", cs.screen_summary);
    }
}

static void run_session(uint32_t gen)
{
    if (gen != s_gen) {
        return;
    }
    /* 新会话接管：清掉旧中断标记；此后 cancel 会再次置位并递增 gen */
    s_cancel = false;
    s_play_stop = false;

    if (!board_audio_is_ready()) {
        enter_error(VOICE_ERR_MIC_UNAVAILABLE);
        return;
    }

    size_t max_samples = (size_t)VP_MAX_RECORD_SEC * VOICE_SAMPLE_RATE;
    size_t wav_cap = VOICE_WAV_HEADER_BYTES + max_samples * sizeof(int16_t);
    uint8_t *wav = (uint8_t *)psram_alloc(wav_cap);
    if (wav == NULL) {
        enter_error(VOICE_ERR_NETWORK);
        return;
    }

    s_live_rms = 0U;
    trace_add(VP_TR_REC_START, (int32_t)max_samples);

    set_state(VOICE_STATE_LISTENING, VOICE_ERR_NONE, "我在听", "松开结束");

    int16_t *pcm_dst = (int16_t *)(void *)(wav + VOICE_WAV_HEADER_BYTES);
    size_t captured = 0U;
    esp_err_t rec = board_audio_record_pcm(pcm_dst, max_samples, &captured,
                                           &s_rec_stop, &s_live_rms);
    s_live_rms = 0U;

    if (s_cancel) {
        free(wav);
        set_state(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        return;
    }
    trace_add(VP_TR_REC_DONE, (int32_t)captured);
    if (rec != ESP_OK) {
        free(wav);
        enter_error(VOICE_ERR_MIC_UNAVAILABLE);
        return;
    }
    if (captured * 1000U < (size_t)VOICE_SAMPLE_RATE * VP_MIN_RECORD_MS) {
        free(wav);
        enter_error(VOICE_ERR_TOO_SHORT);
        return;
    }

    uint32_t pcm_bytes = (uint32_t)(captured * sizeof(int16_t));
    voice_wav_write_header(wav, VOICE_WAV_HEADER_BYTES, VOICE_SAMPLE_RATE,
                           VOICE_CHANNELS, VOICE_BITS_PER_SAMPLE, pcm_bytes);
    size_t wav_len = VOICE_WAV_HEADER_BYTES + pcm_bytes;

    set_state(VOICE_STATE_THINKING, VOICE_ERR_NONE, "想一想...", "正在理解你的意思");

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        free(wav);
        enter_error(VOICE_ERR_OFFLINE);
        return;
    }

    asr_result_t asr = {0};
    asr_http_result_t asr_http = {0};
    int64_t t_asr = esp_timer_get_time();
    trace_add(VP_TR_ASR_START, (int32_t)wav_len);
    esp_err_t asr_err = deepseek_asr_transcribe(wav, wav_len, &asr, &asr_http);
    trace_add(VP_TR_ASR_DONE, (int32_t)((esp_timer_get_time() - t_asr) / 1000));
    ESP_LOGI(TAG, "ASR 阶段耗时 %lld ms", (long long)((esp_timer_get_time() - t_asr) / 1000));
    free(wav);
    wav = NULL;

    if (s_cancel) {
        set_state(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        return;
    }
    if (asr_err != ESP_OK || asr.text[0] == '\0') {
        ESP_LOGW(TAG, "ASR 未取得文本: err=%s http=%d", esp_err_to_name(asr_err),
                 asr_http.http_status);
        enter_error((asr_err == ESP_ERR_INVALID_STATE) ? VOICE_ERR_UNCONFIGURED
                                                       : VOICE_ERR_NETWORK);
        return;
    }

    char summary[CHAT_MAX_SUMMARY_BYTES];
    char full_answer[CHAT_MAX_FULL_ANSWER_BYTES];

    trace_add(VP_TR_CHAT_START, 0);
    set_state(VOICE_STATE_THINKING, VOICE_ERR_NONE, "正在回答", "正在回答");

    chat_stream_cb_t cbs = { .on_delta = chat_delta_cb };
    esp_err_t chat_err = chat_service_send_streaming(asr.text, &cbs, NULL, &s_cancel);
    trace_add(VP_TR_CHAT_DONE, (chat_err == ESP_OK) ? 1 : 0);

    if (s_cancel) {
        set_state(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        return;
    }
    if (chat_err != ESP_OK) {
        enter_error(VOICE_ERR_NETWORK);
        return;
    }

    chat_snapshot_t cs;
    chat_service_get_snapshot(&cs);
    snprintf(summary, sizeof(summary), "%s", cs.screen_summary);
    snprintf(full_answer, sizeof(full_answer), "%s", cs.full_answer);
    if (full_answer[0] == '\0') {
        enter_error(VOICE_ERR_NETWORK);
        return;
    }
    chat_utf8_truncate(full_answer, TTS_MAX_TEXT_BYTES - 1U);
    snprintf(s_play_summary, sizeof(s_play_summary), "%s", summary);
    set_state(VOICE_STATE_THINKING, VOICE_ERR_NONE, "正在回答", summary);

    if (pcm_ring_init(&s_ring, 192U * 1024U) != ESP_OK) {
        enter_error(VOICE_ERR_TTS_UNAVAILABLE);
        return;
    }
    pcm_ring_reset(&s_ring);
    s_play_done = xSemaphoreCreateBinary();
    if (s_play_done == NULL) {
        pcm_ring_deinit(&s_ring);
        enter_error(VOICE_ERR_TTS_UNAVAILABLE);
        return;
    }

    int64_t t_tts = esp_timer_get_time();
    trace_add(VP_TR_TTS_START, (int32_t)strlen(full_answer));
    if (xTaskCreate(playback_task, "tts_play", 6144, NULL, 6, NULL) != pdPASS) {
        vSemaphoreDelete(s_play_done);
        pcm_ring_deinit(&s_ring);
        enter_error(VOICE_ERR_TTS_UNAVAILABLE);
        return;
    }

    tts_http_result_t tts_http = {0};
    esp_err_t tts_err = deepseek_tts_stream(full_answer, TTS_DEFAULT_VOICE,
                                            ring_sink, NULL, &s_cancel, &tts_http);
    trace_add(VP_TR_TTS_DONE, (int32_t)((esp_timer_get_time() - t_tts) / 1000));
    ESP_LOGI(TAG, "TTS 流完成: err=%s http=%d bytes=%u", esp_err_to_name(tts_err),
             tts_http.http_status, (unsigned)tts_http.pcm_bytes_received);

    if (tts_err != ESP_OK) {
        s_play_stop = true;
    }
    pcm_ring_set_eof(&s_ring, true);
    bool play_stopped = false;
    if (s_play_done != NULL) {
        play_stopped = (xSemaphoreTake(s_play_done, pdMS_TO_TICKS(30000)) == pdTRUE);
        vSemaphoreDelete(s_play_done);
        s_play_done = NULL;
    }
    if (play_stopped) {
        pcm_ring_deinit(&s_ring);
    } else {
        /* 播放任务仍未退出：宁可泄漏缓冲，也不要在其使用期间释放 */
        ESP_LOGW(TAG, "播放任务未在超时内退出，保留环形缓冲");
    }

    if (s_cancel || s_play_stop) {
        set_state(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        return;
    }
    if (tts_err != ESP_OK) {
        lock();
        s_snap.tts_failed = true;
        s_snap.err = VOICE_ERR_TTS_UNAVAILABLE;
        s_snap.state_seq++;
        unlock();
        set_state(VOICE_STATE_SUCCESS, VOICE_ERR_TTS_UNAVAILABLE, "笑虾虾", summary);
        return;
    }

    set_state(VOICE_STATE_SUCCESS, VOICE_ERR_NONE, "笑虾虾", summary);
}

static void vp_worker(void *arg)
{
    (void)arg;
    vp_msg_t msg;
    for (;;) {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (msg.type == VP_CMD_START) {
            run_session(msg.gen);
        }
    }
}

esp_err_t voice_pipeline_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(VP_QUEUE_LEN, sizeof(vp_msg_t));
    if (s_lock == NULL || s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.state = VOICE_STATE_IDLE;
    snprintf(s_snap.display_title, sizeof(s_snap.display_title), "%s", "笑虾虾");
    snprintf(s_snap.display_summary, sizeof(s_snap.display_summary), "%s", "按住说话");
    s_snap.state_seq = 1U;

    if (xTaskCreate(vp_worker, "voice_pipe", VP_TASK_STACK, NULL,
                    VP_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_ready = true;
    ESP_LOGI(TAG, "语音流水线已启动（15 s 录音上限，24k→16k 重采样）");
    return ESP_OK;
}

void voice_pipeline_start_listening(void)
{
    if (!s_ready) {
        return;
    }
    /* 播报中按下：立即停止播放并作废旧链路，再排队新会话 */
    s_gen++;
    uint32_t gen = s_gen;
    s_play_stop = true;
    s_rec_stop = false;
    s_cancel = true;

    vp_msg_t msg = { .type = VP_CMD_START, .gen = gen };
    (void)xQueueReset(s_queue);
    (void)xQueueSend(s_queue, &msg, 0);
}

void voice_pipeline_stop_and_submit(void)
{
    if (!s_ready) {
        return;
    }
    s_rec_stop = true;
}

void voice_pipeline_cancel(void)
{
    if (!s_ready) {
        return;
    }
    s_gen++;
    trace_add(VP_TR_CANCEL, 0);
    s_cancel = true;
    s_rec_stop = true;
    s_play_stop = true;
    (void)xQueueReset(s_queue);
    set_state(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
}

void voice_pipeline_get_snapshot(voice_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        memset(out, 0, sizeof(*out));
        out->state = VOICE_STATE_IDLE;
        snprintf(out->display_title, sizeof(out->display_title), "%s", "笑虾虾");
        snprintf(out->display_summary, sizeof(out->display_summary), "%s", "按住说话");
        return;
    }
    lock();
    *out = s_snap;
    out->live_rms = s_live_rms;
    unlock();
}

void voice_pipeline_tick(void)
{
    if (!s_ready) {
        return;
    }
    int64_t now = esp_timer_get_time();
    lock();
    if (s_snap.state == VOICE_STATE_SUCCESS || s_snap.state == VOICE_STATE_ERROR) {
        int64_t hold = (s_snap.state == VOICE_STATE_ERROR) ? VP_ERROR_HOLD_US : VP_SUCCESS_HOLD_US;
        if (now - s_state_entered_us >= hold) {
            s_snap.state = VOICE_STATE_IDLE;
            snprintf(s_snap.display_title, sizeof(s_snap.display_title), "%s", "笑虾虾");
            snprintf(s_snap.display_summary, sizeof(s_snap.display_summary), "%s", "按住说话");
            s_snap.tts_failed = false;
            s_snap.state_seq++;
        }
    }
    unlock();
}

bool voice_pipeline_is_active(void)
{
    return s_ready;
}
