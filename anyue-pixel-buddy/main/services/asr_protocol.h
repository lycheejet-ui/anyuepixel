#pragma once

/*
 * DeepSeek ASR（/v1/tools/asr）协议逻辑（纯 C，可主机测试）
 *
 * - multipart/form-data 头尾构造，字段名固定为 file、文件名 speech.wav；
 * - 响应 JSON 解析：request_id / text / duration_ms；
 * - HTTP 状态映射。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ASR_BOUNDARY          "----AnyueVoiceBoundary7d3f"
#define ASR_MAX_TEXT_BYTES    512U
#define ASR_MAX_REQUEST_ID    64U
#define ASR_MAX_RESPONSE      (8U * 1024U)

typedef enum {
    ASR_OK = 0,
    ASR_EMPTY_TEXT,
    ASR_PARSE_ERROR,
    ASR_HTTP_ERROR,
    ASR_TIMEOUT,
    ASR_NOT_CONFIGURED,
    ASR_OFFLINE,
    ASR_CANCELLED,
} asr_status_t;

typedef struct {
    char text[ASR_MAX_TEXT_BYTES];
    char request_id[ASR_MAX_REQUEST_ID];
    uint32_t duration_ms;
} asr_result_t;

size_t asr_build_multipart_head(char *out, size_t cap);
size_t asr_build_multipart_tail(char *out, size_t cap);

/**
 * @brief 解析 ASR 响应；成功要求 text 非空且为合法 UTF-8。
 */
bool asr_parse_response(const char *body, size_t body_len, asr_result_t *out);

asr_status_t asr_status_from_http(int http_status);

const char *asr_status_text(asr_status_t status);

#ifdef __cplusplus
}
#endif
