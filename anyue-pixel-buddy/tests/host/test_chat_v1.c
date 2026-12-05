/*
 * DeepSeek Chat V1 主机侧单元测试
 *
 * 覆盖：请求组装（含转义/多轮裁剪/参数）、响应解析（成功/缺字段/拒答/围栏）、
 *       HTTP 状态映射、UTF-8 安全截断。
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "chat_config.h"
#include "chat_protocol.h"

static void test_request_build_basic(void)
{
    chat_history_t hist;
    chat_history_init(&hist);

    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    const char *user = "你好，你叫什么名字？";
    assert(chat_build_request_json(&hist, user, out, sizeof(out), &len));
    assert(len > 0U && len < sizeof(out));

    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);

    const cJSON *model = cJSON_GetObjectItemCaseSensitive(root, "model");
    assert(cJSON_IsString(model));
    assert(strcmp(cJSON_GetStringValue(model), CHAT_MODEL) == 0);

    const cJSON *stream = cJSON_GetObjectItemCaseSensitive(root, "stream");
    assert(cJSON_IsBool(stream) && !cJSON_IsTrue(stream));

    const cJSON *thinking = cJSON_GetObjectItemCaseSensitive(root, "thinking");
    assert(cJSON_IsObject(thinking));
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(thinking, "type")),
                  "disabled") == 0);

    const cJSON *fmt = cJSON_GetObjectItemCaseSensitive(root, "response_format");
    assert(cJSON_IsObject(fmt));
    /* 官方 API 不允许 json_object 与 safety_check 共存，V1 固定 text + 提示词约束 JSON */
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(fmt, "type")),
                  "text") == 0);

    const cJSON *safety = cJSON_GetObjectItemCaseSensitive(root, "safety_check");
    assert(cJSON_IsObject(safety));
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(safety, "level")),
                  "high") == 0);

    const cJSON *max_tokens = cJSON_GetObjectItemCaseSensitive(root, "max_tokens");
    assert(cJSON_IsNumber(max_tokens) && (int)max_tokens->valuedouble == CHAT_MAX_TOKENS);

    const cJSON *messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    assert(cJSON_IsArray(messages));
    assert(cJSON_GetArraySize(messages) == 2);

    const cJSON *sys = cJSON_GetArrayItem(messages, 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(sys, "role")), "system") == 0);
    const char *sys_content = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(sys, "content"));
    assert(sys_content != NULL && strstr(sys_content, "JSON") != NULL);

    const cJSON *u = cJSON_GetArrayItem(messages, 1);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(u, "role")), "user") == 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(u, "content")), user) == 0);

    cJSON_Delete(root);
    printf("case 1: request build basic OK\n");
}

static void test_request_escaping(void)
{
    chat_history_t hist;
    chat_history_init(&hist);

    const char *user = "他说\"你好\"\\反斜杠\n第二行\t制表";
    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    assert(chat_build_request_json(&hist, user, out, sizeof(out), &len));

    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);
    const cJSON *messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    const cJSON *u = cJSON_GetArrayItem(messages, 1);
    const char *content = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(u, "content"));
    assert(content != NULL && strcmp(content, user) == 0);
    cJSON_Delete(root);
    printf("case 2: JSON escaping OK\n");
}

static void test_history_trim(void)
{
    chat_history_t hist;
    chat_history_init(&hist);

    assert(chat_history_append(&hist, "u1", "a1"));
    assert(chat_history_append(&hist, "u2", "a2"));
    assert(chat_history_append(&hist, "u3", "a3"));
    assert(chat_history_append(&hist, "u4", "a4"));
    assert(hist.count == 4U);

    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    assert(chat_build_request_json(&hist, "u5", out, sizeof(out), &len));
    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);
    const cJSON *messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    assert(cJSON_GetArraySize(messages) == 10); /* 1 system + 4*2 + 1 current */
    cJSON_Delete(root);

    /* 第五轮写入后丢弃最旧一轮，u2 成为第一条历史 */
    assert(chat_history_append(&hist, "u5", "a5"));
    assert(hist.count == 4U);
    assert(strcmp(hist.turns[0].user, "u2") == 0);
    assert(strcmp(hist.turns[3].user, "u5") == 0);

    assert(chat_build_request_json(&hist, "u6", out, sizeof(out), &len));
    root = cJSON_Parse(out);
    assert(root != NULL);
    messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    const cJSON *first_user = cJSON_GetArrayItem(messages, 1);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first_user, "content")),
                  "u2") == 0);
    cJSON_Delete(root);

    printf("case 3: history trim to 4 turns OK\n");
}

static void test_history_rejects_oversize(void)
{
    chat_history_t hist;
    chat_history_init(&hist);

    char big[CHAT_MAX_USER_BYTES + 8];
    memset(big, 'a', sizeof(big) - 1U);
    big[sizeof(big) - 1U] = '\0';
    assert(!chat_history_append(&hist, big, "a"));
    assert(hist.count == 0U);
    printf("case 4: oversize history rejected OK\n");
}

static void test_utf8_truncate(void)
{
    char s[128];
    /* 20 个汉字 = 60 字节 */
    for (int i = 0; i < 20; i++) {
        memcpy(s + i * 3, "汉", 3);
    }
    s[60] = '\0';

    size_t n = chat_utf8_truncate(s, 32U);
    assert(n == 30U); /* 10 个汉字，未切断 */
    assert(strlen(s) == 30U);
    assert(chat_utf8_char_count(s) == 10U);

    n = chat_utf8_truncate(s, 31U);
    assert(n == 30U);
    printf("case 5: UTF-8 safe truncate OK\n");
}

static const char *k_envelope_ok =
    "{"
    "\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\","
    "\"content\":\"{\\\"screen_summary\\\":\\\"我叫笑虾虾\\\",\\\"full_answer\\\":\\\"我叫笑虾虾，是你的桌面伙伴。\\\"}\"},"
    "\"finish_reason\":\"stop\"}],"
    "\"usage\":{\"prompt_tokens\":11,\"completion_tokens\":22,\"total_tokens\":33}"
    "}";

static void test_parse_success(void)
{
    chat_result_t out;
    assert(chat_parse_response(k_envelope_ok, strlen(k_envelope_ok), &out));
    assert(out.state == CHAT_STATE_SUCCESS);
    assert(strcmp(out.screen_summary, "我叫笑虾虾") == 0);
    assert(strstr(out.full_answer, "桌面伙伴") != NULL);
    assert(!out.summary_derived);
    assert(out.usage.prompt_tokens == 11U);
    assert(out.usage.completion_tokens == 22U);
    assert(out.usage.total_tokens == 33U);
    printf("case 6: parse success OK\n");
}

static void test_parse_missing_summary(void)
{
    const char *body =
        "{\"choices\":[{\"message\":{\"content\":\"{\\\"full_answer\\\":\\\"这是完整回答，用于派生屏幕摘要。\\\"}\"},"
        "\"finish_reason\":\"stop\"}]}";
    chat_result_t out;
    assert(chat_parse_response(body, strlen(body), &out));
    assert(out.state == CHAT_STATE_SUCCESS);
    assert(out.summary_derived);
    assert(out.screen_summary[0] != '\0');
    printf("case 7: missing summary derived OK\n");
}

static void test_parse_missing_full_answer(void)
{
    const char *body =
        "{\"choices\":[{\"message\":{\"content\":\"{\\\"screen_summary\\\":\\\"只有摘要\\\"}\"},"
        "\"finish_reason\":\"stop\"}]}";
    chat_result_t out;
    assert(!chat_parse_response(body, strlen(body), &out));
    assert(out.state == CHAT_STATE_PARSE_ERROR);
    assert(out.screen_summary[0] == '\0');
    assert(out.full_answer[0] == '\0');
    printf("case 8: missing full_answer rejected OK\n");
}

static void test_parse_malformed(void)
{
    chat_result_t out;
    assert(!chat_parse_response("not json", 8U, &out));
    assert(out.state == CHAT_STATE_PARSE_ERROR);

    const char *bad_inner =
        "{\"choices\":[{\"message\":{\"content\":\"{oops}\"},\"finish_reason\":\"stop\"}]}";
    assert(!chat_parse_response(bad_inner, strlen(bad_inner), &out));
    assert(out.state == CHAT_STATE_PARSE_ERROR);
    printf("case 9: malformed JSON rejected OK\n");
}

static void test_parse_refusal(void)
{
    const char *body =
        "{\"choices\":[{\"message\":{\"content\":\"\",\"refusal\":\"blocked\"},"
        "\"finish_reason\":\"stop\"}]}";
    chat_result_t out;
    assert(!chat_parse_response(body, strlen(body), &out));
    assert(out.state == CHAT_STATE_CONTENT_FILTERED);

    const char *filtered =
        "{\"choices\":[{\"message\":{\"content\":\"{}\"},\"finish_reason\":\"content_filter\"}]}";
    assert(!chat_parse_response(filtered, strlen(filtered), &out));
    assert(out.state == CHAT_STATE_CONTENT_FILTERED);
    printf("case 10: refusal / content_filter OK\n");
}

static void test_parse_empty_content(void)
{
    const char *body =
        "{\"choices\":[{\"message\":{\"content\":\"\"},\"finish_reason\":\"stop\"}]}";
    chat_result_t out;
    assert(!chat_parse_response(body, strlen(body), &out));
    assert(out.state == CHAT_STATE_PARSE_ERROR);
    printf("case 11: empty content rejected OK\n");
}

static void test_parse_code_fence(void)
{
    const char *body =
        "{\"choices\":[{\"message\":{\"content\":\"```json\\n{\\\"screen_summary\\\":\\\"你好\\\",\\\"full_answer\\\":\\\"你好呀，很高兴见到你。\\\"}\\n```\"},"
        "\"finish_reason\":\"stop\"}]}";
    chat_result_t out;
    assert(chat_parse_response(body, strlen(body), &out));
    assert(out.state == CHAT_STATE_SUCCESS);
    assert(strcmp(out.screen_summary, "你好") == 0);
    printf("case 12: code fence tolerated OK\n");
}

static void test_http_mapping(void)
{
    const char *risk = "{\"error\":{\"message\":\"Content Exists Risk\"}}";
    assert(chat_state_from_http(400, risk, strlen(risk)) == CHAT_STATE_CONTENT_FILTERED);
    assert(chat_state_from_http(400, "{}", 2U) == CHAT_STATE_ERROR);
    assert(chat_state_from_http(401, NULL, 0U) == CHAT_STATE_AUTH_ERROR);
    assert(chat_state_from_http(402, NULL, 0U) == CHAT_STATE_INSUFFICIENT_BALANCE);
    assert(chat_state_from_http(403, NULL, 0U) == CHAT_STATE_PERMISSION_ERROR);
    assert(chat_state_from_http(429, NULL, 0U) == CHAT_STATE_RATE_LIMITED);
    assert(chat_state_from_http(500, NULL, 0U) == CHAT_STATE_ERROR);
    assert(chat_state_from_http(503, NULL, 0U) == CHAT_STATE_ERROR);
    assert(chat_state_from_http(504, NULL, 0U) == CHAT_STATE_ERROR);
    assert(chat_state_from_http(200, NULL, 0U) == CHAT_STATE_SUCCESS);
    printf("case 13: HTTP status mapping OK\n");
}

static void test_state_text(void)
{
    assert(strcmp(chat_state_text(CHAT_STATE_NOT_CONFIGURED), "未配置 DeepSeek Key") == 0);
    assert(chat_state_text(CHAT_STATE_SUCCESS)[0] != '\0');
    assert(strcmp(chat_state_name(CHAT_STATE_RATE_LIMITED), "RATE_LIMITED") == 0);
    printf("case 14: state text OK\n");
}

static void test_request_size_bound(void)
{
    chat_history_t hist;
    chat_history_init(&hist);

    char user[CHAT_MAX_USER_BYTES];
    char assistant[CHAT_MAX_FULL_ANSWER_BYTES];
    memset(user, 0, sizeof(user));
    memset(assistant, 0, sizeof(assistant));
    for (size_t i = 0; i + 3U < sizeof(user); i += 3U) {
        memcpy(user + i, "问", 3);
    }
    for (size_t i = 0; i + 3U < sizeof(assistant); i += 3U) {
        memcpy(assistant + i, "答", 3);
    }

    for (int i = 0; i < 4; i++) {
        assert(chat_history_append(&hist, user, assistant));
    }

    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    assert(chat_build_request_json(&hist, user, out, sizeof(out), &len));
    assert(len + 1U <= CHAT_MAX_REQUEST_BYTES);
    assert(len > 4000U);
    printf("case 15: worst-case request fits %u/%u bytes OK\n",
           (unsigned)len, (unsigned)CHAT_MAX_REQUEST_BYTES);
}

static void test_history_assistant_is_json(void)
{
    chat_history_t hist;
    chat_history_init(&hist);
    assert(chat_history_append_ex(&hist, "问题", "屏幕摘要", "完整回答内容"));

    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    assert(chat_build_request_json(&hist, "下一问", out, sizeof(out), &len));

    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);
    const cJSON *messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    assert(cJSON_GetArraySize(messages) == 4); /* system + user + assistant + user */

    const cJSON *asst = cJSON_GetArrayItem(messages, 2);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asst, "role")),
                  "assistant") == 0);
    const char *content = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asst, "content"));
    assert(content != NULL);

    cJSON *inner = cJSON_Parse(content);
    assert(inner != NULL);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(inner, "screen_summary")),
                  "屏幕摘要") == 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(inner, "full_answer")),
                  "完整回答内容") == 0);
    cJSON_Delete(inner);
    cJSON_Delete(root);
    printf("case 16: assistant history is JSON OK\n");
}

static void test_language_directive(void)
{
    chat_history_t hist;
    chat_history_init(&hist);
    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;

    chat_set_language(CHAT_LANG_CANTONESE);
    assert(chat_build_request_json(&hist, "你好", out, sizeof(out), &len));
    assert(strstr(out, "Cantonese mode") != NULL);

    chat_set_language(CHAT_LANG_MANDARIN);
    assert(chat_build_request_json(&hist, "你好", out, sizeof(out), &len));
    assert(strstr(out, "Mandarin mode") != NULL);

    chat_set_language(CHAT_LANG_CANTONESE);
    printf("case 17: language directive OK\n");
}

int main(void)
{
    test_request_build_basic();
    test_request_escaping();
    test_history_trim();
    test_history_rejects_oversize();
    test_utf8_truncate();
    test_parse_success();
    test_parse_missing_summary();
    test_parse_missing_full_answer();
    test_parse_malformed();
    test_parse_refusal();
    test_parse_empty_content();
    test_parse_code_fence();
    test_http_mapping();
    test_state_text();
    test_request_size_bound();
    test_history_assistant_is_json();
    test_language_directive();

    printf("test_chat_v1: ALL 17 CASES PASSED\n");
    return 0;
}
