#pragma once

/*
 * DeepSeek ASR HTTPS 客户端（multipart/form-data 上传 WAV）
 *
 * 只在后台任务调用；不自动重试，避免重复计费。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "asr_protocol.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int http_status;
    bool tls_error;
} asr_http_result_t;

/**
 * @brief 上传 WAV 并识别
 *
 * @param wav       完整 WAV（含 44 B 头）
 * @param wav_len   WAV 字节数
 * @param out       解析结果
 * @param res       可选 HTTP 结果
 */
esp_err_t deepseek_asr_transcribe(const uint8_t *wav, size_t wav_len,
                                  asr_result_t *out, asr_http_result_t *res);

#ifdef __cplusplus
}
#endif
