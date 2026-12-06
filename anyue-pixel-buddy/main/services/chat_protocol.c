#include "chat_protocol.h"
#include "chat_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "json_util.h"

/* ------------------------------------------------------------------ */
/* UTF-8 工具                                                          */
/* ------------------------------------------------------------------ */

static size_t utf8_seq_len(unsigned char c)
{
    if (c < 0x80U) {
        return 1U;
    }
    if ((c & 0xE0U) == 0xC0U) {
        return 2U;
    }
    if ((c & 0xF0U) == 0xE0U) {
        return 3U;
    }
    if ((c & 0xF8U) == 0xF0U) {
        return 4U;
    }
    return 1U; /* 非法首字节按单字节处理，避免死循环 */
}

size_t chat_utf8_truncate(char *s, size_t max_bytes)
{
    if (s == NULL || max_bytes == 0U) {
        return 0U;
    }
    size_t len = strlen(s);
    if (len <= max_bytes) {
        return len;
    }

    size_t cut = 0U;
    size_t i = 0U;
    while (i < len && i < max_bytes) {
        size_t n = utf8_seq_len((unsigned char)s[i]);
        if (i + n > max_bytes) {
            break;
        }
        i += n;
        cut = i;
    }
    s[cut] = '\0';
    return cut;
}

size_t chat_utf8_char_count(const char *s)
{
    if (s == NULL) {
        return 0U;
    }
    size_t count = 0U;
    size_t i = 0U;
    size_t len = strlen(s);
    while (i < len) {
        size_t n = utf8_seq_len((unsigned char)s[i]);
        if (i + n > len) {
            break;
        }
        i += n;
        count++;
    }
    return count;
}

/* 按字符数上限 + 字节上限双重截断（先按字符，再按字节兜底） */
static void copy_truncated_chars(const char *src, char *dst, size_t cap, size_t max_chars)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (src == NULL) {
        return;
    }

    size_t i = 0U;
    size_t out = 0U;
    size_t chars = 0U;
    size_t len = strlen(src);
    while (i < len && chars < max_chars) {
        size_t n = utf8_seq_len((unsigned char)src[i]);
        if (i + n > len || out + n >= cap) {
            break;
        }
        memcpy(dst + out, src + i, n);
        i += n;
        out += n;
        chars++;
    }
    dst[out] = '\0';
}

/* ------------------------------------------------------------------ */
/* 多轮上下文                                                          */
/* ------------------------------------------------------------------ */

void chat_history_init(chat_history_t *hist)
{
    if (hist == NULL) {
        return;
    }
    memset(hist, 0, sizeof(*hist));
}

void chat_history_clear(chat_history_t *hist)
{
    chat_history_init(hist);
}

bool chat_history_append_ex(chat_history_t *hist, const char *user,
                            const char *summary, const char *assistant)
{
    if (hist == NULL || user == NULL || assistant == NULL) {
        return false;
    }
    if (user[0] == '\0' || assistant[0] == '\0') {
        return false;
    }
    if (strlen(user) >= CHAT_MAX_USER_BYTES ||
        strlen(assistant) >= CHAT_MAX_FULL_ANSWER_BYTES) {
        return false;
    }
    if (summary != NULL && strlen(summary) >= CHAT_MAX_SUMMARY_BYTES) {
        return false;
    }

    if (hist->count >= CHAT_HISTORY_TURNS) {
        memmove(&hist->turns[0], &hist->turns[1],
                sizeof(chat_turn_t) * (CHAT_HISTORY_TURNS - 1U));
        hist->count = CHAT_HISTORY_TURNS - 1U;
    }

    chat_turn_t *slot = &hist->turns[hist->count];
    memset(slot, 0, sizeof(*slot));
    memcpy(slot->user, user, strlen(user) + 1U);
    memcpy(slot->assistant, assistant, strlen(assistant) + 1U);
    if (summary != NULL && summary[0] != '\0') {
        memcpy(slot->summary, summary, strlen(summary) + 1U);
    } else {
        /* 摘要缺省时用回答开头代替，保证回填 JSON 结构完整 */
        copy_truncated_chars(assistant, slot->summary, sizeof(slot->summary),
                             CHAT_SUMMARY_TARGET_CHARS);
    }
    hist->count++;
    return true;
}

bool chat_history_append(chat_history_t *hist, const char *user, const char *assistant)
{
    return chat_history_append_ex(hist, user, NULL, assistant);
}

/* ------------------------------------------------------------------ */
/* 请求组装                                                            */
/* ------------------------------------------------------------------ */

static bool add_message(cJSON *messages, const char *role, const char *content)
{
    cJSON *msg = cJSON_CreateObject();
    if (msg == NULL) {
        return false;
    }
    if (cJSON_AddStringToObject(msg, "role", role) == NULL ||
        cJSON_AddStringToObject(msg, "content", content) == NULL) {
        cJSON_Delete(msg);
        return false;
    }
    cJSON_AddItemToArray(messages, msg);
    return true;
}

/*
 * 历史 assistant 消息必须以 JSON 字符串回填。
 * 若直接放 full_answer 纯文本，模型会在第 3 轮左右模仿纯文本、放弃 JSON 输出。
 */
static bool add_assistant_turn(cJSON *messages, const chat_turn_t *turn)
{
    cJSON *obj = cJSON_CreateObject();
    if (obj == NULL) {
        return false;
    }

    bool ok = cJSON_AddStringToObject(obj, "screen_summary", turn->summary) != NULL &&
              cJSON_AddStringToObject(obj, "full_answer", turn->assistant) != NULL;
    char *printed = ok ? cJSON_PrintUnformatted(obj) : NULL;
    if (printed != NULL) {
        ok = add_message(messages, "assistant", printed);
        cJSON_free(printed);
    } else {
        ok = false;
    }
    cJSON_Delete(obj);
    return ok;
}

bool chat_build_request_json(const chat_history_t *hist,
                             const char *user_text,
                             char *out, size_t out_cap, size_t *out_len)
{
    if (user_text == NULL || out == NULL || out_cap == 0U) {
        return false;
    }
    if (user_text[0] == '\0' || strlen(user_text) >= CHAT_MAX_USER_BYTES) {
        return false;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return false;
    }

    bool ok = false;
    cJSON *messages = NULL;
    cJSON *thinking = NULL;
    cJSON *response_format = NULL;
    cJSON *safety = NULL;
    char *printed = NULL;

    do {
        if (cJSON_AddStringToObject(root, "model", chat_get_model()) == NULL) {
            break;
        }

        messages = cJSON_AddArrayToObject(root, "messages");
        if (messages == NULL) {
            break;
        }
        char sysbuf[2560];
        int sysn = snprintf(sysbuf, sizeof(sysbuf), "%s\n\n%s",
                            k_chat_system_prompt, chat_language_directive());
        if (sysn <= 0 || (size_t)sysn >= sizeof(sysbuf)) {
            break;
        }
        if (!add_message(messages, "system", sysbuf)) {
            break;
        }

        size_t turns = (hist != NULL) ? hist->count : 0U;
        if (turns > CHAT_HISTORY_TURNS) {
            turns = CHAT_HISTORY_TURNS;
        }
        bool hist_ok = true;
        for (size_t i = 0U; i < turns; i++) {
            if (!add_message(messages, "user", hist->turns[i].user) ||
                !add_assistant_turn(messages, &hist->turns[i])) {
                hist_ok = false;
                break;
            }
        }
        if (!hist_ok) {
            break;
        }

        if (!add_message(messages, "user", user_text)) {
            break;
        }

        if (cJSON_AddBoolToObject(root, "stream", 0) == NULL) {
            break;
        }

        thinking = cJSON_AddObjectToObject(root, "thinking");
        if (thinking == NULL ||
            cJSON_AddStringToObject(thinking, "type", "disabled") == NULL) {
            break;
        }

        response_format = cJSON_AddObjectToObject(root, "response_format");
        if (response_format == NULL ||
            cJSON_AddStringToObject(response_format, "type", CHAT_RESPONSE_FORMAT) == NULL) {
            break;
        }

        safety = cJSON_AddObjectToObject(root, "safety_check");
        if (safety == NULL ||
            cJSON_AddStringToObject(safety, "level", "high") == NULL) {
            break;
        }

        if (cJSON_AddNumberToObject(root, "max_tokens", CHAT_MAX_TOKENS) == NULL) {
            break;
        }

        printed = cJSON_PrintUnformatted(root);
        if (printed == NULL) {
            break;
        }

        size_t len = strlen(printed);
        if (len + 1U > out_cap) {
            break;
        }
        memcpy(out, printed, len + 1U);
        if (out_len != NULL) {
            *out_len = len;
        }
        ok = true;
    } while (0);

    if (printed != NULL) {
        cJSON_free(printed);
    }
    cJSON_Delete(root);
    return ok;
}

bool chat_build_stream_request_json(const chat_history_t *hist, const char *user_text,
                                    const char *system_prompt, uint32_t max_tokens,
                                    char *out, size_t out_cap, size_t *out_len)
{
    if (hist == NULL || user_text == NULL || user_text[0] == '\0' ||
        system_prompt == NULL || out == NULL || out_cap == 0U) {
        return false;
    }
    if (strlen(user_text) >= CHAT_MAX_USER_BYTES || max_tokens == 0U) {
        return false;
    }

    bool ok = false;
    cJSON *root = cJSON_CreateObject();
    cJSON *messages = NULL;
    cJSON *thinking = NULL;
    cJSON *safety = NULL;
    char *printed = NULL;

    do {
        if (root == NULL) {
            break;
        }
        if (cJSON_AddStringToObject(root, "model", chat_get_model()) == NULL ||
            cJSON_AddBoolToObject(root, "stream", true) == NULL ||
            cJSON_AddNumberToObject(root, "max_tokens", (double)max_tokens) == NULL) {
            break;
        }

        thinking = cJSON_AddObjectToObject(root, "thinking");
        if (thinking == NULL || cJSON_AddStringToObject(thinking, "type", "disabled") == NULL) {
            break;
        }
        safety = cJSON_AddObjectToObject(root, "safety_check");
        if (safety == NULL || cJSON_AddStringToObject(safety, "level", "high") == NULL) {
            break;
        }

        messages = cJSON_AddArrayToObject(root, "messages");
        if (messages == NULL || !add_message(messages, "system", system_prompt)) {
            break;
        }
        size_t turns = (hist->count > CHAT_HISTORY_TURNS) ? CHAT_HISTORY_TURNS : hist->count;
        bool hist_ok = true;
        for (size_t i = 0U; i < turns; i++) {
            if (!add_message(messages, "user", hist->turns[i].user) ||
                !add_message(messages, "assistant", hist->turns[i].assistant)) {
                hist_ok = false;
                break;
            }
        }
        if (!hist_ok || !add_message(messages, "user", user_text)) {
            break;
        }

        printed = cJSON_PrintUnformatted(root);
        if (printed == NULL) {
            break;
        }
        size_t len = strlen(printed);
        if (len + 1U > out_cap) {
            break;
        }
        memcpy(out, printed, len + 1U);
        if (out_len != NULL) {
            *out_len = len;
        }
        ok = true;
    } while (0);

    if (printed != NULL) {
        cJSON_free(printed);
    }
    cJSON_Delete(root);
    return ok;
}
/* ------------------------------------------------------------------ */

static void set_parse_error(chat_result_t *out)
{
    out->state = CHAT_STATE_PARSE_ERROR;
    out->screen_summary[0] = '\0';
    out->full_answer[0] = '\0';
    out->summary_derived = false;
}

/* 去掉首尾空白与可选的 ``` / ```json 围栏（模型偶尔违规时的防御性处理） */
static char *strip_code_fence(char *s)
{
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0U && isspace((unsigned char)s[len - 1U])) {
        s[--len] = '\0';
    }

    if (len < 6U || strncmp(s, "```", 3U) != 0) {
        return s;
    }

    char *first_nl = strchr(s, '\n');
    if (first_nl == NULL) {
        return s;
    }
    char *body = first_nl + 1;

    size_t body_len = strlen(body);
    while (body_len > 0U && isspace((unsigned char)body[body_len - 1U])) {
        body[--body_len] = '\0';
    }
    if (body_len >= 3U && strcmp(body + body_len - 3U, "```") == 0) {
        body[body_len - 3U] = '\0';
    }
    while (*body != '\0' && isspace((unsigned char)*body)) {
        body++;
    }
    return body;
}

static bool parse_content_json(const char *content, chat_result_t *out)
{
    char *copy = (char *)malloc(strlen(content) + 1U);
    if (copy == NULL) {
        return false;
    }
    strcpy(copy, content);

    char *json_text = strip_code_fence(copy);
    cJSON *inner = json_util_parse_object(json_text, strlen(json_text), CHAT_MAX_RESPONSE_BYTES);
    if (inner == NULL) {
        free(copy);
        return false;
    }

    bool ok = false;
    const cJSON *j_summary = cJSON_GetObjectItemCaseSensitive(inner, "screen_summary");
    const cJSON *j_full = cJSON_GetObjectItemCaseSensitive(inner, "full_answer");

    const char *summary = cJSON_IsString(j_summary) ? cJSON_GetStringValue(j_summary) : NULL;
    const char *full = cJSON_IsString(j_full) ? cJSON_GetStringValue(j_full) : NULL;

    if (full != NULL && full[0] != '\0' && json_util_is_valid_utf8(full, strlen(full))) {
        copy_truncated_chars(full, out->full_answer, sizeof(out->full_answer),
                             CHAT_MAX_FULL_ANSWER_BYTES);
        out->full_answer[sizeof(out->full_answer) - 1U] = '\0';

        if (summary != NULL && summary[0] != '\0' &&
            json_util_is_valid_utf8(summary, strlen(summary))) {
            copy_truncated_chars(summary, out->screen_summary, sizeof(out->screen_summary),
                                 CHAT_SUMMARY_TARGET_CHARS);
            out->summary_derived = false;
        } else {
            /* 不发明内容：由 full_answer 截断派生屏幕摘要 */
            copy_truncated_chars(out->full_answer, out->screen_summary,
                                 sizeof(out->screen_summary), CHAT_SUMMARY_TARGET_CHARS);
            out->summary_derived = true;
        }
        ok = out->screen_summary[0] != '\0';
    }

    cJSON_Delete(inner);
    free(copy);
    return ok;
}

bool chat_parse_response(const char *body, size_t body_len, chat_result_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    if (body == NULL || body_len == 0U) {
        set_parse_error(out);
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, CHAT_MAX_RESPONSE_BYTES);
    if (root == NULL) {
        set_parse_error(out);
        return false;
    }

    const cJSON *j_error = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (cJSON_IsObject(j_error)) {
        /* 上游错误体：状态由 HTTP 映射决定，这里只标记失败 */
        out->state = CHAT_STATE_ERROR;
        cJSON_Delete(root);
        return false;
    }

    const cJSON *choices = cJSON_GetObjectItemCaseSensitive(root, "choices");
    if (!cJSON_IsArray(choices) || cJSON_GetArraySize(choices) <= 0) {
        set_parse_error(out);
        cJSON_Delete(root);
        return false;
    }

    const cJSON *choice0 = cJSON_GetArrayItem(choices, 0);
    const cJSON *j_finish = cJSON_GetObjectItemCaseSensitive(choice0, "finish_reason");
    const cJSON *message = cJSON_GetObjectItemCaseSensitive(choice0, "message");
    if (!cJSON_IsObject(message)) {
        set_parse_error(out);
        cJSON_Delete(root);
        return false;
    }

    const cJSON *j_refusal = cJSON_GetObjectItemCaseSensitive(message, "refusal");
    if (cJSON_IsString(j_refusal)) {
        const char *refusal = cJSON_GetStringValue(j_refusal);
        if (refusal != NULL && refusal[0] != '\0') {
            out->state = CHAT_STATE_CONTENT_FILTERED;
            cJSON_Delete(root);
            return false;
        }
    }

    if (cJSON_IsString(j_finish)) {
        const char *finish = cJSON_GetStringValue(j_finish);
        if (finish != NULL &&
            (strcmp(finish, "content_filter") == 0 || strcmp(finish, "refusal") == 0)) {
            out->state = CHAT_STATE_CONTENT_FILTERED;
            cJSON_Delete(root);
            return false;
        }
    }

    const cJSON *j_content = cJSON_GetObjectItemCaseSensitive(message, "content");
    const char *content = cJSON_IsString(j_content) ? cJSON_GetStringValue(j_content) : NULL;
    if (content == NULL || content[0] == '\0') {
        set_parse_error(out);
        cJSON_Delete(root);
        return false;
    }

    bool ok = parse_content_json(content, out);
    if (!ok) {
        set_parse_error(out);
        cJSON_Delete(root);
        return false;
    }

    const cJSON *usage = cJSON_GetObjectItemCaseSensitive(root, "usage");
    if (cJSON_IsObject(usage)) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(usage, "prompt_tokens");
        const cJSON *c = cJSON_GetObjectItemCaseSensitive(usage, "completion_tokens");
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(usage, "total_tokens");
        if (cJSON_IsNumber(p) && p->valuedouble >= 0) {
            out->usage.prompt_tokens = (uint32_t)p->valuedouble;
        }
        if (cJSON_IsNumber(c) && c->valuedouble >= 0) {
            out->usage.completion_tokens = (uint32_t)c->valuedouble;
        }
        if (cJSON_IsNumber(t) && t->valuedouble >= 0) {
            out->usage.total_tokens = (uint32_t)t->valuedouble;
        }
    }

    out->state = CHAT_STATE_SUCCESS;
    cJSON_Delete(root);
    return true;
}

/* ------------------------------------------------------------------ */
/* 状态映射与文案                                                      */
/* ------------------------------------------------------------------ */

static bool body_contains(const char *body, size_t len, const char *needle)
{
    if (body == NULL || needle == NULL || needle[0] == '\0' || len == 0U) {
        return false;
    }
    size_t nlen = strlen(needle);
    if (nlen > len) {
        return false;
    }
    for (size_t i = 0U; i + nlen <= len; i++) {
        if (memcmp(body + i, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

chat_state_t chat_state_from_http(int http_status, const char *body, size_t body_len)
{
    if (http_status >= 200 && http_status < 300) {
        return CHAT_STATE_SUCCESS;
    }
    switch (http_status) {
    case 400:
        if (body_contains(body, body_len, "Content Exists Risk") ||
            body_contains(body, body_len, "content_filter")) {
            return CHAT_STATE_CONTENT_FILTERED;
        }
        return CHAT_STATE_ERROR;
    case 401:
        return CHAT_STATE_AUTH_ERROR;
    case 402:
        return CHAT_STATE_INSUFFICIENT_BALANCE;
    case 403:
        return CHAT_STATE_PERMISSION_ERROR;
    case 429:
        return CHAT_STATE_RATE_LIMITED;
    case 408:
    case 413:
    case 422:
    case 500:
    case 502:
    case 503:
    case 504:
        return CHAT_STATE_ERROR;
    default:
        return CHAT_STATE_ERROR;
    }
}

const char *chat_state_text(chat_state_t state)
{
    switch (state) {
    case CHAT_STATE_NOT_CONFIGURED:
        return "未配置 DeepSeek Key";
    case CHAT_STATE_WAITING_FOR_WIFI:
        return "等待联网";
    case CHAT_STATE_IDLE:
        return "准备就绪";
    case CHAT_STATE_CONNECTING:
        return "正在连接…";
    case CHAT_STATE_THINKING:
        return "正在思考…";
    case CHAT_STATE_SUCCESS:
        return "已回答";
    case CHAT_STATE_ERROR:
        return "网络或服务异常";
    case CHAT_STATE_RATE_LIMITED:
        return "请求太频繁，稍后再试";
    case CHAT_STATE_INSUFFICIENT_BALANCE:
        return "账户余额不足";
    case CHAT_STATE_AUTH_ERROR:
        return "密钥无效";
    case CHAT_STATE_PERMISSION_ERROR:
        return "账号无权限";
    case CHAT_STATE_PARSE_ERROR:
        return "回答格式异常";
    case CHAT_STATE_CONTENT_FILTERED:
        return "这个话题我暂时不能回答";
    case CHAT_STATE_CANCELLED:
        return "已取消";
    default:
        return "未知状态";
    }
}

const char *chat_state_name(chat_state_t state)
{
    switch (state) {
    case CHAT_STATE_NOT_CONFIGURED:
        return "NOT_CONFIGURED";
    case CHAT_STATE_WAITING_FOR_WIFI:
        return "WAITING_FOR_WIFI";
    case CHAT_STATE_IDLE:
        return "IDLE";
    case CHAT_STATE_CONNECTING:
        return "CONNECTING";
    case CHAT_STATE_THINKING:
        return "THINKING";
    case CHAT_STATE_SUCCESS:
        return "SUCCESS";
    case CHAT_STATE_ERROR:
        return "ERROR";
    case CHAT_STATE_RATE_LIMITED:
        return "RATE_LIMITED";
    case CHAT_STATE_INSUFFICIENT_BALANCE:
        return "INSUFFICIENT_BALANCE";
    case CHAT_STATE_AUTH_ERROR:
        return "AUTH_ERROR";
    case CHAT_STATE_PERMISSION_ERROR:
        return "PERMISSION_ERROR";
    case CHAT_STATE_PARSE_ERROR:
        return "PARSE_ERROR";
    case CHAT_STATE_CONTENT_FILTERED:
        return "CONTENT_FILTERED";
    case CHAT_STATE_CANCELLED:
        return "CANCELLED";
    default:
        return "UNKNOWN";
    }
}
