#pragma once

/*
 * DeepSeek TTS（/v1/tools/tts）协议逻辑（纯 C，可主机测试）
 *
 * - 请求 JSON：text / voice_id / format=pcm / filter_markdown；
 * - 响应为裸 PCM（24 kHz / 16-bit / mono），非 JSON；
 * - HTTP 状态与 Content-Type 校验。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TTS_DEFAULT_VOICE   "stella"
#define TTS_MAX_TEXT_BYTES  768U
#define TTS_MAX_JSON_BYTES  (64U * 1024U)

typedef enum {
    TTS_OK = 0,
    TTS_HTTP_ERROR,
    TTS_TIMEOUT,
    TTS_BAD_CONTENT,
    TTS_TRUNCATED,
    TTS_NOT_CONFIGURED,
    TTS_OFFLINE,
    TTS_CANCELLED,
    TTS_TOO_LONG,
} tts_status_t;

bool tts_build_request_json(const char *text, const char *voice_id,
                            char *out, size_t cap, size_t *out_len);

bool tts_content_type_is_pcm(const char *content_type);

tts_status_t tts_status_from_http(int http_status);

const char *tts_status_text(tts_status_t status);

#ifdef __cplusplus
}
#endif
