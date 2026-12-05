#include "tts_protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

bool tts_build_request_json(const char *text, const char *voice_id,
                            char *out, size_t cap, size_t *out_len)
{
    if (text == NULL || text[0] == '\0' || out == NULL || cap == 0U) {
        return false;
    }
    if (strlen(text) >= TTS_MAX_TEXT_BYTES) {
        return false;
    }
    const char *voice = (voice_id != NULL && voice_id[0] != '\0') ? voice_id : TTS_DEFAULT_VOICE;

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return false;
    }

    bool ok = false;
    char *printed = NULL;
    if (cJSON_AddStringToObject(root, "text", text) != NULL &&
        cJSON_AddStringToObject(root, "voice_id", voice) != NULL &&
        cJSON_AddStringToObject(root, "format", "pcm") != NULL &&
        cJSON_AddBoolToObject(root, "filter_markdown", true) != NULL) {
        printed = cJSON_PrintUnformatted(root);
        if (printed != NULL) {
            size_t len = strlen(printed);
            if (len + 1U <= cap) {
                memcpy(out, printed, len + 1U);
                if (out_len != NULL) {
                    *out_len = len;
                }
                ok = true;
            }
        }
    }

    if (printed != NULL) {
        cJSON_free(printed);
    }
    cJSON_Delete(root);
    return ok;
}

static bool ascii_contains_ci(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL) {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

bool tts_content_type_is_pcm(const char *content_type)
{
    if (content_type == NULL) {
        return false;
    }
    /* 允许 audio/pcm、audio/x-pcm、application/octet-stream 等，但不接受 JSON */
    if (ascii_contains_ci(content_type, "json")) {
        return false;
    }
    return ascii_contains_ci(content_type, "pcm") ||
           ascii_contains_ci(content_type, "octet-stream") ||
           ascii_contains_ci(content_type, "audio/");
}

tts_status_t tts_status_from_http(int http_status)
{
    switch (http_status) {
    case 200:
        return TTS_OK;
    case 400:
        return TTS_HTTP_ERROR;
    case 408:
    case 504:
        return TTS_TIMEOUT;
    case 429:
    case 503:
        return TTS_HTTP_ERROR;
    default:
        return (http_status >= 200 && http_status < 300) ? TTS_OK : TTS_HTTP_ERROR;
    }
}

const char *tts_status_text(tts_status_t status)
{
    switch (status) {
    case TTS_OK:
        return "合成完成";
    case TTS_HTTP_ERROR:
        return "语音合成失败";
    case TTS_TIMEOUT:
        return "语音合成超时";
    case TTS_BAD_CONTENT:
        return "语音数据异常";
    case TTS_TRUNCATED:
        return "语音数据不完整";
    case TTS_NOT_CONFIGURED:
        return "未配置 DeepSeek Key";
    case TTS_OFFLINE:
        return "等待联网";
    case TTS_CANCELLED:
        return "已取消";
    case TTS_TOO_LONG:
        return "回答过长";
    default:
        return "语音合成失败";
    }
}
