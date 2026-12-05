#pragma once

/*
 * DeepSeek TTS HTTPS 客户端（/v1/tools/tts）
 *
 * 响应为裸 PCM（24 kHz/16-bit/mono），下载过程中按 3:2 重采样为 16 kHz，
 * 输出缓冲位于 PSRAM，调用方负责释放。支持 stop_flag 即时中断。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "tts_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int http_status;
    size_t pcm_bytes_received; /*!< 24 kHz 原始字节数 */
    bool truncated;
    bool bad_content_type;
} tts_http_result_t;

typedef esp_err_t (*tts_pcm_sink_t)(const int16_t *pcm16k, size_t samples, void *ctx);

/**
 * @brief 流式合成：边下载边重采样，把 16 kHz PCM 交给 sink（不整段缓冲）
 */
esp_err_t deepseek_tts_stream(const char *text, const char *voice_id,
                              tts_pcm_sink_t sink, void *sink_ctx,
                              volatile bool *stop_flag, tts_http_result_t *res);

/**
 * @brief 合成语音并输出 16 kHz 单声道 PCM
 *
 * @param text        待合成文本（应为 Chat 的 full_answer）
 * @param voice_id    音色，NULL 使用 TTS_DEFAULT_VOICE
 * @param out_pcm     输出缓冲指针（PSRAM，调用方 free）
 * @param out_samples 输出样本数
 * @param stop_flag   可选中断标志
 */
esp_err_t deepseek_tts_synthesize(const char *text, const char *voice_id,
                                  int16_t **out_pcm, size_t *out_samples,
                                  volatile bool *stop_flag,
                                  tts_http_result_t *res);

#ifdef __cplusplus
}
#endif
