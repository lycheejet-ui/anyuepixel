#include "asr_protocol.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "json_util.h"

size_t asr_build_multipart_head(char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return 0U;
    }
    int n = snprintf(out, cap,
                     "--" ASR_BOUNDARY "\r\n"
                     "Content-Disposition: form-data; name=\"file\"; filename=\"speech.wav\"\r\n"
                     "Content-Type: audio/wav\r\n"
                     "\r\n");
    if (n <= 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0U;
    }
    return (size_t)n;
}

size_t asr_build_multipart_tail(char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return 0U;
    }
    int n = snprintf(out, cap, "\r\n--" ASR_BOUNDARY "--\r\n");
    if (n <= 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0U;
    }
    return (size_t)n;
}

bool asr_parse_response(const char *body, size_t body_len, asr_result_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (body == NULL || body_len == 0U) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, ASR_MAX_RESPONSE);
    if (root == NULL) {
        return false;
    }

    bool ok = false;
    const cJSON *j_text = cJSON_GetObjectItemCaseSensitive(root, "text");
    if (cJSON_IsString(j_text)) {
        const char *text = cJSON_GetStringValue(j_text);
        if (text != NULL && text[0] != '\0' &&
            strlen(text) < sizeof(out->text) &&
            json_util_is_valid_utf8(text, strlen(text))) {
            memcpy(out->text, text, strlen(text) + 1U);

            const cJSON *j_id = cJSON_GetObjectItemCaseSensitive(root, "request_id");
            if (cJSON_IsString(j_id)) {
                const char *id = cJSON_GetStringValue(j_id);
                if (id != NULL && strlen(id) < sizeof(out->request_id)) {
                    memcpy(out->request_id, id, strlen(id) + 1U);
                }
            }
            const cJSON *j_dur = cJSON_GetObjectItemCaseSensitive(root, "duration_ms");
            if (cJSON_IsNumber(j_dur) && j_dur->valuedouble >= 0 &&
                j_dur->valuedouble < 1200000.0) {
                out->duration_ms = (uint32_t)j_dur->valuedouble;
            }
            ok = true;
        }
    }

    cJSON_Delete(root);
    return ok;
}

asr_status_t asr_status_from_http(int http_status)
{
    switch (http_status) {
    case 200:
        return ASR_OK;
    case 400:
    case 413:
    case 422:
        return ASR_HTTP_ERROR;
    case 408:
    case 504:
        return ASR_TIMEOUT;
    case 429:
    case 503:
        return ASR_HTTP_ERROR;
    default:
        return (http_status >= 200 && http_status < 300) ? ASR_OK : ASR_HTTP_ERROR;
    }
}

const char *asr_status_text(asr_status_t status)
{
    switch (status) {
    case ASR_OK:
        return "识别完成";
    case ASR_EMPTY_TEXT:
        return "没听清，再说一次";
    case ASR_PARSE_ERROR:
        return "识别结果异常";
    case ASR_HTTP_ERROR:
        return "语音识别失败";
    case ASR_TIMEOUT:
        return "识别超时";
    case ASR_NOT_CONFIGURED:
        return "未配置 DeepSeek Key";
    case ASR_OFFLINE:
        return "等待联网";
    case ASR_CANCELLED:
        return "已取消";
    default:
        return "语音识别失败";
    }
}
