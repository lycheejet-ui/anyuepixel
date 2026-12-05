#include "board_audio.h"
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"

static const char *TAG = "board_audio";

#define AUDIO_SAMPLE_RATE       16000U
#define AUDIO_BITS_PER_SAMPLE   16U
#define AUDIO_CHANNELS          2U
#define AUDIO_MIC_GAIN_DB       24.0f
#define AUDIO_TONE_CHUNK_FRAMES 256U
#define AUDIO_MIC_READ_FRAMES   512U

static SemaphoreHandle_t s_audio_mutex = NULL;
static esp_codec_dev_handle_t s_spk_dev = NULL;
static esp_codec_dev_handle_t s_mic_dev = NULL;
static bool s_audio_ready = false;
static int s_volume = 60;
static bool s_muted = false;

static int clamp_volume(int vol)
{
    if (vol < 0) {
        return 0;
    }
    if (vol > 100) {
        return 100;
    }
    return vol;
}

esp_err_t board_audio_init(int initial_volume, bool initial_mute)
{
    if (s_audio_ready) {
        return ESP_OK;
    }

    if (s_audio_mutex == NULL) {
        s_audio_mutex = xSemaphoreCreateMutex();
        if (s_audio_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    s_spk_dev = bsp_audio_codec_speaker_init();
    if (s_spk_dev == NULL) {
        ESP_LOGE(TAG, "ES8311 扬声器编解码初始化失败");
        return ESP_FAIL;
    }

    s_mic_dev = bsp_audio_codec_microphone_init();
    if (s_mic_dev == NULL) {
        ESP_LOGE(TAG, "ES7210 麦克风 ADC 初始化失败");
        return ESP_FAIL;
    }

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = AUDIO_BITS_PER_SAMPLE,
        .channel = AUDIO_CHANNELS,
        .sample_rate = AUDIO_SAMPLE_RATE,
    };

    if (esp_codec_dev_open(s_spk_dev, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "打开扬声器输出通道失败");
        return ESP_FAIL;
    }

    s_volume = clamp_volume(initial_volume);
    s_muted = initial_mute;
    esp_codec_dev_set_out_vol(s_spk_dev, s_volume);
    esp_codec_dev_set_out_mute(s_spk_dev, s_muted);

    s_audio_ready = true;
    ESP_LOGI(TAG, "音频子系统就绪 (16kHz/16bit/2ch, vol=%d, mute=%d)", s_volume, s_muted ? 1 : 0);
    return ESP_OK;
}

bool board_audio_is_ready(void)
{
    return s_audio_ready;
}

esp_err_t board_audio_set_volume(int vol_0_100)
{
    if (!s_audio_ready || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int target = clamp_volume(vol_0_100);
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_volume = target;
    int rc = ESP_CODEC_DEV_OK;
    if (!s_muted) {
        rc = esp_codec_dev_set_out_vol(s_spk_dev, s_volume);
    }
    xSemaphoreGive(s_audio_mutex);

    return (rc == ESP_CODEC_DEV_OK) ? ESP_OK : ESP_FAIL;
}

esp_err_t board_audio_set_mute(bool mute)
{
    if (!s_audio_ready || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_muted = mute;
    int rc = esp_codec_dev_set_out_mute(s_spk_dev, s_muted);
    if (rc == ESP_CODEC_DEV_OK && !s_muted) {
        // ES8311 静音可能将寄存器音量归零，解除静音后显式恢复音量
        rc = esp_codec_dev_set_out_vol(s_spk_dev, s_volume);
    }
    xSemaphoreGive(s_audio_mutex);

    return (rc == ESP_CODEC_DEV_OK) ? ESP_OK : ESP_FAIL;
}

esp_err_t board_audio_play_test_tone(void)
{
    if (!s_audio_ready || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    if (s_muted || s_volume == 0) {
        xSemaphoreGive(s_audio_mutex);
        ESP_LOGI(TAG, "当前处于静音或音量为 0，跳过测试音播放");
        return ESP_OK;
    }

    int16_t pcm[AUDIO_TONE_CHUNK_FRAMES * AUDIO_CHANNELS];
    const float freq_hz = 880.0f;
    const float two_pi = 6.2831853f;
    const float amp = 6000.0f;
    const int total_chunks = 8; // 8 * 256 / 16000 = 128 ms

    int rc = ESP_CODEC_DEV_OK;
    uint32_t sample_idx = 0;
    for (int c = 0; c < total_chunks; c++) {
        for (uint32_t i = 0; i < AUDIO_TONE_CHUNK_FRAMES; i++) {
            float phase = two_pi * freq_hz * ((float)sample_idx / (float)AUDIO_SAMPLE_RATE);
            int16_t val = (int16_t)(sinf(phase) * amp);
            pcm[i * 2] = val;
            pcm[i * 2 + 1] = val;
            sample_idx++;
        }
        rc = esp_codec_dev_write(s_spk_dev, pcm, sizeof(pcm));
        if (rc != ESP_CODEC_DEV_OK) {
            break;
        }
    }

    // 写入一帧静音尾音以清干净 DMA 尾端残留
    memset(pcm, 0, sizeof(pcm));
    esp_codec_dev_write(s_spk_dev, pcm, sizeof(pcm));

    xSemaphoreGive(s_audio_mutex);
    return (rc == ESP_CODEC_DEV_OK) ? ESP_OK : ESP_FAIL;
}

esp_err_t board_audio_sample_mic_rms(uint16_t *out_rms)
{
    if (out_rms == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_rms = 0;

    if (!s_audio_ready || s_mic_dev == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = AUDIO_BITS_PER_SAMPLE,
        .channel = AUDIO_CHANNELS,
        .sample_rate = AUDIO_SAMPLE_RATE,
    };

    if (esp_codec_dev_open(s_mic_dev, &fs) != ESP_CODEC_DEV_OK) {
        xSemaphoreGive(s_audio_mutex);
        ESP_LOGE(TAG, "打开 ES7210 录音通道失败");
        return ESP_FAIL;
    }
    esp_codec_dev_set_in_gain(s_mic_dev, AUDIO_MIC_GAIN_DB);

    int16_t pcm[AUDIO_MIC_READ_FRAMES * AUDIO_CHANNELS];
    int rc = esp_codec_dev_read(s_mic_dev, pcm, sizeof(pcm));
    esp_codec_dev_close(s_mic_dev);

    xSemaphoreGive(s_audio_mutex);

    if (rc != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "读取麦克风 PCM 失败");
        return ESP_FAIL;
    }

    uint64_t sum_sq = 0;
    const uint32_t sample_count = AUDIO_MIC_READ_FRAMES * AUDIO_CHANNELS;
    for (uint32_t i = 0; i < sample_count; i++) {
        int32_t s = pcm[i];
        sum_sq += (uint64_t)(s * s);
    }
    double mean_sq = (double)sum_sq / (double)sample_count;
    *out_rms = (uint16_t)sqrt(mean_sq);

    ESP_LOGI(TAG, "单次麦克风采样 RMS=%u", (unsigned)*out_rms);
    return ESP_OK;
}

esp_err_t board_audio_record_pcm(int16_t *out_mono_pcm,
                                 size_t max_samples,
                                 size_t *out_samples,
                                 volatile bool *stop_flag,
                                 volatile uint16_t *out_live_rms)
{
    if (out_mono_pcm == NULL || out_samples == NULL || max_samples == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_samples = 0U;
    if (out_live_rms != NULL) {
        *out_live_rms = 0U;
    }
    if (!s_audio_ready || s_mic_dev == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = AUDIO_BITS_PER_SAMPLE,
        .channel = AUDIO_CHANNELS,
        .sample_rate = AUDIO_SAMPLE_RATE,
    };

    if (esp_codec_dev_open(s_mic_dev, &fs) != ESP_CODEC_DEV_OK) {
        xSemaphoreGive(s_audio_mutex);
        ESP_LOGE(TAG, "打开 ES7210 录音通道失败");
        return ESP_FAIL;
    }
    esp_codec_dev_set_in_gain(s_mic_dev, AUDIO_MIC_GAIN_DB);

    int16_t stereo_chunk[AUDIO_MIC_READ_FRAMES * AUDIO_CHANNELS];
    size_t captured = 0U;
    esp_err_t ret = ESP_OK;

    while (captured < max_samples) {
        if (stop_flag != NULL && *stop_flag) {
            break;
        }
        int rc = esp_codec_dev_read(s_mic_dev, stereo_chunk, sizeof(stereo_chunk));
        if (rc != ESP_CODEC_DEV_OK) {
            ret = ESP_FAIL;
            break;
        }

        size_t remain = max_samples - captured;
        size_t take = (AUDIO_MIC_READ_FRAMES < remain) ? AUDIO_MIC_READ_FRAMES : remain;
        uint64_t sum_sq = 0;

        for (size_t i = 0; i < take; i++) {
            int32_t mono = ((int32_t)stereo_chunk[i * 2U] + (int32_t)stereo_chunk[i * 2U + 1U]) / 2;
            out_mono_pcm[captured + i] = (int16_t)mono;
            sum_sq += (uint64_t)(mono * mono);
        }
        captured += take;

        if (out_live_rms != NULL && take > 0U) {
            *out_live_rms = (uint16_t)sqrt((double)sum_sq / (double)take);
        }
    }

    esp_codec_dev_close(s_mic_dev);
    xSemaphoreGive(s_audio_mutex);

    *out_samples = captured;
    return ret;
}

esp_err_t board_audio_play_pcm_mono(const int16_t *mono_pcm,
                                    size_t sample_count,
                                    volatile bool *stop_flag)
{
    if (mono_pcm == NULL || sample_count == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_audio_ready || s_spk_dev == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    if (s_muted || s_volume == 0) {
        xSemaphoreGive(s_audio_mutex);
        return ESP_OK;
    }

    int16_t stereo_chunk[AUDIO_TONE_CHUNK_FRAMES * AUDIO_CHANNELS];
    size_t played = 0U;
    int rc = ESP_CODEC_DEV_OK;

    while (played < sample_count) {
        if (stop_flag != NULL && *stop_flag) {
            break;
        }
        size_t remain = sample_count - played;
        size_t frames = (remain < AUDIO_TONE_CHUNK_FRAMES) ? remain : AUDIO_TONE_CHUNK_FRAMES;
        for (size_t i = 0; i < frames; i++) {
            int16_t s = mono_pcm[played + i];
            stereo_chunk[i * 2U] = s;
            stereo_chunk[i * 2U + 1U] = s;
        }
        if (frames < AUDIO_TONE_CHUNK_FRAMES) {
            memset(&stereo_chunk[frames * AUDIO_CHANNELS], 0,
                   (AUDIO_TONE_CHUNK_FRAMES - frames) * AUDIO_CHANNELS * sizeof(int16_t));
        }

        rc = esp_codec_dev_write(s_spk_dev, stereo_chunk, sizeof(stereo_chunk));
        if (rc != ESP_CODEC_DEV_OK) {
            break;
        }
        played += frames;
    }

    memset(stereo_chunk, 0, sizeof(stereo_chunk));
    (void)esp_codec_dev_write(s_spk_dev, stereo_chunk, sizeof(stereo_chunk));

    xSemaphoreGive(s_audio_mutex);
    return (rc == ESP_CODEC_DEV_OK) ? ESP_OK : ESP_FAIL;
}

/* ---------------- 流式播放（供 TTS 边收边播） ---------------- */

static bool s_stream_active = false;

esp_err_t board_audio_play_stream_begin(void)
{
    if (!s_audio_ready || s_spk_dev == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_stream_active) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_stream_active = true;
    return ESP_OK;
}

esp_err_t board_audio_play_stream_write(const int16_t *mono_pcm, size_t sample_count,
                                        volatile bool *stop_flag)
{
    if (!s_stream_active || mono_pcm == NULL || sample_count == 0U) {
        return ESP_ERR_INVALID_STATE;
    }

    int16_t stereo_chunk[AUDIO_TONE_CHUNK_FRAMES * AUDIO_CHANNELS];
    size_t played = 0U;
    int rc = ESP_CODEC_DEV_OK;

    while (played < sample_count) {
        if (stop_flag != NULL && *stop_flag) {
            return ESP_ERR_INVALID_STATE;
        }
        size_t remain = sample_count - played;
        size_t frames = (remain < AUDIO_TONE_CHUNK_FRAMES) ? remain : AUDIO_TONE_CHUNK_FRAMES;
        for (size_t i = 0; i < frames; i++) {
            int16_t s = mono_pcm[played + i];
            stereo_chunk[i * 2U] = s;
            stereo_chunk[i * 2U + 1U] = s;
        }
        if (frames < AUDIO_TONE_CHUNK_FRAMES) {
            memset(&stereo_chunk[frames * AUDIO_CHANNELS], 0,
                   (AUDIO_TONE_CHUNK_FRAMES - frames) * AUDIO_CHANNELS * sizeof(int16_t));
        }
        rc = esp_codec_dev_write(s_spk_dev, stereo_chunk, sizeof(stereo_chunk));
        if (rc != ESP_CODEC_DEV_OK) {
            return ESP_FAIL;
        }
        played += frames;
    }
    return ESP_OK;
}

esp_err_t board_audio_play_stream_end(void)
{
    if (!s_stream_active) {
        return ESP_ERR_INVALID_STATE;
    }
    int16_t silence[AUDIO_TONE_CHUNK_FRAMES * AUDIO_CHANNELS] = {0};
    (void)esp_codec_dev_write(s_spk_dev, silence, sizeof(silence));
    s_stream_active = false;
    xSemaphoreGive(s_audio_mutex);
    return ESP_OK;
}
