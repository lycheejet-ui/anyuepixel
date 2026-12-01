/*
 * 笑虾虾语音助手后台服务
 *
 * - 独立任务完成 ES7210 录音、44 B RIFF/WAVE 头封装、POST /v1/assistant/turn 裸 audio/wav 上传、
 *   结构化短摘要解析以及 optional TTS WAV 下载与可打断播放。
 * - 音频与网络大缓冲均分配于 PSRAM 并用后即释；UI 只读写轻量快照与投递异步命令。
 */

#include "voice_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api_client.h"
#include "api_contract.h"
#include "board_audio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "power_manager.h"
#include "wifi_manager.h"

static const char *TAG = "voice_svc";

#define VOICE_TASK_STACK       8192U
#define VOICE_TASK_PRIO        5U
#define VOICE_QUEUE_LEN        6U
#define VOICE_POST_SPEAK_HOLD_US (10LL * 1000000LL)
#define VOICE_ERROR_HOLD_US      (5LL * 1000000LL)

typedef enum {
    CMD_START_LISTEN = 0,
} voice_cmd_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static bool s_ready;
static voice_snapshot_t s_snap;
static int64_t s_state_entered_us;
static bool s_worker_busy;

static volatile bool s_rec_stop;
static volatile bool s_play_stop;
static volatile bool s_cancel_requested;
static volatile uint16_t s_live_rms;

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

static void *alloc_psram_or_heap(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = malloc(size);
    }
    return p;
}

static void set_state_locked(voice_state_t state,
                             voice_err_t err,
                             const char *title,
                             const char *summary)
{
    s_snap.state = state;
    s_snap.err = err;
    s_snap.tts_failed = (err == VOICE_ERR_TTS_UNAVAILABLE);
    if (title != NULL) {
        snprintf(s_snap.display_title, sizeof(s_snap.display_title), "%s", title);
    }
    if (summary != NULL) {
        snprintf(s_snap.display_summary, sizeof(s_snap.display_summary), "%s", summary);
    }
    s_snap.state_seq++;
    s_state_entered_us = esp_timer_get_time();
}

static void enter_error(voice_err_t err)
{
    lock();
    s_snap.has_pending_action = false;
    s_snap.pending_action_type = VOICE_ACTION_NONE;
    s_snap.pending_action_title[0] = '\0';
    set_state_locked(VOICE_STATE_ERROR, err,
                     voice_friendly_error_text(err),
                     "按住重试");
    unlock();
}

static void play_tts_if_available(const voice_turn_response_t *resp)
{
    if (!resp->has_tts || s_play_stop || s_cancel_requested) {
        return;
    }

    uint8_t *wav_buf = (uint8_t *)alloc_psram_or_heap(VOICE_MAX_TTS_BYTES);
    if (wav_buf == NULL) {
        lock();
        s_snap.tts_failed = true;
        s_snap.err = VOICE_ERR_TTS_UNAVAILABLE;
        s_snap.state_seq++;
        unlock();
        return;
    }

    size_t downloaded = 0U;
    api_client_result_t dl_res = {0};
    esp_err_t err = api_client_download_url(resp->tts_url, wav_buf,
                                            VOICE_MAX_TTS_BYTES, &downloaded, &dl_res);

    const int16_t *pcm = NULL;
    size_t samples = 0U;
    bool valid_wav = (err == ESP_OK && dl_res.http_status >= 200 && dl_res.http_status < 300) &&
                     voice_wav_parse_mono_16k(wav_buf, downloaded, &pcm, &samples);

    if (!valid_wav) {
        free(wav_buf);
        lock();
        /* TTS 失败时严格保留屏幕文字回答，仅附带轻微提示 */
        s_snap.tts_failed = true;
        s_snap.err = VOICE_ERR_TTS_UNAVAILABLE;
        s_snap.state_seq++;
        unlock();
        return;
    }

    if (!s_play_stop && !s_cancel_requested) {
        (void)board_audio_play_pcm_mono(pcm, samples, &s_play_stop);
    }
    free(wav_buf);
}

static void run_voice_turn(void)
{
    if (!board_audio_is_ready()) {
        enter_error(VOICE_ERR_MIC_UNAVAILABLE);
        return;
    }

    size_t wav_cap = VOICE_WAV_HEADER_BYTES + VOICE_MAX_RECORD_SAMPLES * sizeof(int16_t);
    uint8_t *wav_buf = (uint8_t *)alloc_psram_or_heap(wav_cap);
    if (wav_buf == NULL) {
        enter_error(VOICE_ERR_NETWORK);
        return;
    }

    s_rec_stop = false;
    s_cancel_requested = false;
    s_live_rms = 0U;

    lock();
    s_snap.has_pending_action = false;
    s_snap.pending_action_type = VOICE_ACTION_NONE;
    s_snap.pending_action_title[0] = '\0';
    set_state_locked(VOICE_STATE_LISTENING, VOICE_ERR_NONE, "我在听", "松开结束");
    unlock();

    size_t captured_samples = 0U;
    int16_t *pcm_dst = (int16_t *)(void *)(wav_buf + VOICE_WAV_HEADER_BYTES);
    esp_err_t rec_err = board_audio_record_pcm(pcm_dst, VOICE_MAX_RECORD_SAMPLES,
                                               &captured_samples, &s_rec_stop, &s_live_rms);
    s_live_rms = 0U;

    if (s_cancel_requested) {
        free(wav_buf);
        lock();
        set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        unlock();
        return;
    }

    if (rec_err != ESP_OK) {
        free(wav_buf);
        enter_error(VOICE_ERR_MIC_UNAVAILABLE);
        return;
    }

    if (captured_samples < VOICE_MIN_RECORD_SAMPLES) {
        free(wav_buf);
        enter_error(VOICE_ERR_TOO_SHORT);
        return;
    }

    if (!api_client_is_configured()) {
        free(wav_buf);
        enter_error(VOICE_ERR_UNCONFIGURED);
        return;
    }

    wifi_mgr_status_t wifi = {0};
    wifi_manager_get_status(&wifi);
    if (!wifi.connected) {
        free(wav_buf);
        enter_error(VOICE_ERR_OFFLINE);
        return;
    }

    uint32_t pcm_bytes = (uint32_t)(captured_samples * sizeof(int16_t));
    size_t hdr_len = voice_wav_write_header(wav_buf, VOICE_WAV_HEADER_BYTES,
                                            VOICE_SAMPLE_RATE, VOICE_CHANNELS,
                                            VOICE_BITS_PER_SAMPLE, pcm_bytes);
    size_t wav_len = hdr_len + (size_t)pcm_bytes;

    lock();
    set_state_locked(VOICE_STATE_THINKING, VOICE_ERR_NONE, "想一想...", "正在理解你的意思");
    unlock();

    char *resp_buf = (char *)alloc_psram_or_heap(VOICE_MAX_BODY_BYTES + 1U);
    if (resp_buf == NULL) {
        free(wav_buf);
        enter_error(VOICE_ERR_NETWORK);
        return;
    }

    api_client_result_t api_res = {0};
    esp_err_t post_err = api_client_post_binary(API_PATH_ASSISTANT_TURN,
                                                "audio/wav",
                                                wav_buf,
                                                wav_len,
                                                resp_buf,
                                                VOICE_MAX_BODY_BYTES + 1U,
                                                &api_res);
    free(wav_buf);
    wav_buf = NULL;

    if (s_cancel_requested) {
        free(resp_buf);
        lock();
        set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        unlock();
        return;
    }

    voice_turn_response_t parsed = {0};
    bool ok = (post_err == ESP_OK && !api_res.truncated &&
               api_res.http_status >= 200 && api_res.http_status < 300) &&
              voice_parse_turn_json(resp_buf, (size_t)api_res.body_len, &parsed);
    free(resp_buf);
    resp_buf = NULL;

    if (!ok) {
        ESP_LOGW(TAG, "语音回合失败: err=%s http=%d",
                 esp_err_to_name(post_err), api_res.http_status);
        enter_error((api_res.http_status == 422) ? VOICE_ERR_EMPTY_ASR : VOICE_ERR_NETWORK);
        return;
    }

    voice_state_t next_state = voice_state_after_turn(&parsed, parsed.has_tts);
    s_play_stop = false;

    lock();
    s_snap.has_pending_action = parsed.has_pending_action;
    s_snap.pending_action_type = parsed.pending_action_type;
    snprintf(s_snap.pending_action_title, sizeof(s_snap.pending_action_title),
             "%s", parsed.pending_action_title);
    set_state_locked(next_state, VOICE_ERR_NONE,
                     parsed.display_title, parsed.display_summary);
    unlock();

    play_tts_if_available(&parsed);

    lock();
    /* 播报完成后维持可读结果，等待静默归位或用户点击/打断 */
    s_state_entered_us = esp_timer_get_time();
    unlock();
}

static void voice_worker(void *arg)
{
    (void)arg;
    voice_cmd_t cmd;

    for (;;) {
        if (xQueueReceive(s_queue, &cmd, portMAX_DELAY) == pdTRUE) {
            if (cmd == CMD_START_LISTEN) {
                s_worker_busy = true;
                power_manager_set_timeout_inhibited(true);
                run_voice_turn();
                power_manager_set_timeout_inhibited(false);
                s_worker_busy = false;
            }
        }
    }
}

esp_err_t voice_service_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(VOICE_QUEUE_LEN, sizeof(voice_cmd_t));
    if (s_lock == NULL || s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_snap, 0, sizeof(s_snap));
    set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");

    if (xTaskCreate(voice_worker, "voice_svc", VOICE_TASK_STACK,
                    NULL, VOICE_TASK_PRIO, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "笑虾虾语音服务已启动（16 kHz 单声道 WAV 直传 + 打断）");
    return ESP_OK;
}

void voice_service_get_snapshot(voice_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (!s_ready) {
        memset(out, 0, sizeof(*out));
        out->state = VOICE_STATE_IDLE;
        snprintf(out->display_title, sizeof(out->display_title), "笑虾虾");
        snprintf(out->display_summary, sizeof(out->display_summary), "按住说话");
        return;
    }

    lock();
    *out = s_snap;
    out->live_rms = s_live_rms;
    unlock();
}

void voice_service_start_listening(void)
{
    if (!s_ready) {
        return;
    }

    /* 若正在播报或等待归位，先立即中断 TTS 实现即时 Barge-in */
    s_play_stop = true;
    s_cancel_requested = false;
    s_rec_stop = false;

    voice_cmd_t cmd = CMD_START_LISTEN;
    (void)xQueueReset(s_queue);
    (void)xQueueSend(s_queue, &cmd, 0);
}

void voice_service_stop_and_submit(void)
{
    if (!s_ready) {
        return;
    }
    s_rec_stop = true;
}

void voice_service_cancel(void)
{
    if (!s_ready) {
        return;
    }
    s_cancel_requested = true;
    s_rec_stop = true;
    s_play_stop = true;
    (void)xQueueReset(s_queue);
    power_manager_set_timeout_inhibited(false);

    lock();
    s_snap.has_pending_action = false;
    s_snap.pending_action_type = VOICE_ACTION_NONE;
    s_snap.pending_action_title[0] = '\0';
    set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
    unlock();
}

void voice_service_confirm_pending_action(bool accept)
{
    if (!s_ready) {
        return;
    }
    lock();
    if (!s_snap.has_pending_action) {
        unlock();
        return;
    }
    char action_title[64] = {0};
    snprintf(action_title, sizeof(action_title), "%s", s_snap.pending_action_title);
    s_snap.has_pending_action = false;
    s_snap.pending_action_type = VOICE_ACTION_NONE;
    s_snap.pending_action_title[0] = '\0';

    if (accept) {
        set_state_locked(VOICE_STATE_SUCCESS, VOICE_ERR_NONE, "记好啦！", action_title);
    } else {
        set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
    }
    unlock();
}

void voice_service_tick(void)
{
    if (!s_ready || s_worker_busy) {
        return;
    }

    int64_t now = esp_timer_get_time();
    lock();
    if (!s_snap.has_pending_action &&
        (s_snap.state == VOICE_STATE_SPEAKING ||
         s_snap.state == VOICE_STATE_SUCCESS ||
         s_snap.state == VOICE_STATE_ERROR)) {
        int64_t hold = (s_snap.state == VOICE_STATE_ERROR)
                           ? VOICE_ERROR_HOLD_US
                           : VOICE_POST_SPEAK_HOLD_US;
        if ((now - s_state_entered_us) >= hold) {
            set_state_locked(VOICE_STATE_IDLE, VOICE_ERR_NONE, "笑虾虾", "按住说话");
        }
    }
    unlock();
}
