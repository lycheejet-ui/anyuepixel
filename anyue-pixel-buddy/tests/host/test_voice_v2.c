/*
 * V2/V3 协议与重采样主机测试
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asr_protocol.h"
#include "cJSON.h"
#include "pcm_resample.h"
#include "sse_parser.h"
#include "tts_protocol.h"
#include "chat_protocol.h"

static void test_resample_dc(void)
{
    pcm_rs_t st;
    pcm_rs_init(&st);
    int16_t in[300];
    for (int i = 0; i < 300; i++) {
        in[i] = 1000;
    }
    int16_t out[512];
    size_t n = pcm_rs_24k_to_16k(&st, in, 300, out, 512);
    assert(n == 200U);
    for (size_t i = 0; i < n; i++) {
        assert(out[i] == 1000);
    }
    printf("case 1: resample DC OK\n");
}

static void test_resample_ramp(void)
{
    pcm_rs_t st;
    pcm_rs_init(&st);
    int16_t in[30];
    for (int i = 0; i < 30; i++) {
        in[i] = (int16_t)(i * 100);
    }
    int16_t out[64];
    size_t n = pcm_rs_24k_to_16k(&st, in, 30, out, 64);
    assert(n == 20U);
    /* 线性插值：输出应单调递增且落在输入范围内 */
    for (size_t i = 1; i < n; i++) {
        assert(out[i] >= out[i - 1]);
        assert(out[i] <= 2900);
    }
    printf("case 2: resample ramp OK\n");
}

static void test_resample_chunked(void)
{
    pcm_rs_t st;
    pcm_rs_init(&st);
    int16_t a[15], b[15];
    for (int i = 0; i < 15; i++) {
        a[i] = 500;
        b[i] = 500;
    }
    int16_t out[64];
    size_t n1 = pcm_rs_24k_to_16k(&st, a, 15, out, 64);
    size_t n2 = pcm_rs_24k_to_16k(&st, b, 15, out + n1, 64 - n1);
    assert(n1 + n2 == 20U);
    for (size_t i = 0; i < n1 + n2; i++) {
        assert(out[i] == 500);
    }
    printf("case 3: resample chunk continuity OK\n");
}

static void test_multipart(void)
{
    char head[256];
    char tail[96];
    size_t h = asr_build_multipart_head(head, sizeof(head));
    size_t t = asr_build_multipart_tail(tail, sizeof(tail));
    assert(h > 0U && t > 0U);
    assert(strstr(head, "name=\"file\"") != NULL);
    assert(strstr(head, "filename=\"speech.wav\"") != NULL);
    assert(strstr(head, "audio/wav") != NULL);
    assert(strstr(head, ASR_BOUNDARY) != NULL);
    assert(strstr(tail, ASR_BOUNDARY) != NULL);
    assert(strstr(tail, "--\r\n") != NULL);
    printf("case 4: ASR multipart OK\n");
}

static void test_asr_parse(void)
{
    const char *ok = "{\"request_id\":\"req-1\",\"text\":\"今日广州天气点样？\",\"duration_ms\":3200}";
    asr_result_t out;
    assert(asr_parse_response(ok, strlen(ok), &out));
    assert(strcmp(out.text, "今日广州天气点样？") == 0);
    assert(strcmp(out.request_id, "req-1") == 0);
    assert(out.duration_ms == 3200U);

    const char *empty = "{\"request_id\":\"r\",\"text\":\"\",\"duration_ms\":10}";
    assert(!asr_parse_response(empty, strlen(empty), &out));

    const char *bad = "{\"request_id\":\"r\"}";
    assert(!asr_parse_response(bad, strlen(bad), &out));

    assert(!asr_parse_response("not json", 8U, &out));
    printf("case 5: ASR response parse OK\n");
}

static void test_asr_status(void)
{
    assert(asr_status_from_http(200) == ASR_OK);
    assert(asr_status_from_http(400) == ASR_HTTP_ERROR);
    assert(asr_status_from_http(408) == ASR_TIMEOUT);
    assert(asr_status_from_http(413) == ASR_HTTP_ERROR);
    assert(asr_status_from_http(429) == ASR_HTTP_ERROR);
    assert(asr_status_from_http(503) == ASR_HTTP_ERROR);
    assert(asr_status_from_http(504) == ASR_TIMEOUT);
    printf("case 6: ASR status mapping OK\n");
}

static void test_tts_json(void)
{
    char out[1024];
    size_t len = 0U;
    assert(tts_build_request_json("你好\"笑虾虾\"", NULL, out, sizeof(out), &len));
    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "voice_id")),
                  "stella") == 0);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "format")),
                  "pcm") == 0);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "filter_markdown")));
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "text")),
                  "你好\"笑虾虾\"") == 0);
    cJSON_Delete(root);

    assert(tts_build_request_json("hi", "tide", out, sizeof(out), &len));
    root = cJSON_Parse(out);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "voice_id")),
                  "tide") == 0);
    cJSON_Delete(root);
    printf("case 7: TTS request JSON OK\n");
}

static void test_tts_content_type(void)
{
    assert(tts_content_type_is_pcm("audio/pcm"));
    assert(tts_content_type_is_pcm("application/octet-stream"));
    assert(!tts_content_type_is_pcm("application/json"));
    assert(!tts_content_type_is_pcm(NULL));
    printf("case 8: TTS content-type check OK\n");
}

static void test_tts_status(void)
{
    assert(tts_status_from_http(200) == TTS_OK);
    assert(tts_status_from_http(400) == TTS_HTTP_ERROR);
    assert(tts_status_from_http(429) == TTS_HTTP_ERROR);
    assert(tts_status_from_http(503) == TTS_HTTP_ERROR);
    assert(tts_status_from_http(504) == TTS_TIMEOUT);
    printf("case 9: TTS status mapping OK\n");
}


static int s_sse_count;
static char s_sse_last[256];
static void sse_cb(const char *data, size_t len, void *ctx)
{
    (void)ctx;
    s_sse_count++;
    size_t n = (len < sizeof(s_sse_last) - 1U) ? len : sizeof(s_sse_last) - 1U;
    memcpy(s_sse_last, data, n);
    s_sse_last[n] = '\0';
}

static void test_sse(void)
{
    sse_parser_t p;
    s_sse_count = 0;
    sse_parser_init(&p, sse_cb, NULL);

    const char *a = "data: {\"x\":1}\n\n";
    sse_parser_feed(&p, a, strlen(a));
    assert(s_sse_count == 1 && strcmp(s_sse_last, "{\"x\":1}") == 0);

    /* 分片 + CRLF + 多条事件 */
    const char *b1 = "data: {\"y\":2}\r";
    const char *b2 = "\n\r\ndata: [DONE]\n\n";
    sse_parser_feed(&p, b1, strlen(b1));
    sse_parser_feed(&p, b2, strlen(b2));
    assert(s_sse_count == 3);
    assert(strcmp(s_sse_last, "[DONE]") == 0);
    printf("case 10: SSE parser OK\n");
}

static void test_stream_request(void)
{
    chat_history_t hist;
    chat_history_init(&hist);
    assert(chat_history_append_ex(&hist, "上一问", "上一摘要", "上一回答"));

    char out[CHAT_MAX_REQUEST_BYTES];
    size_t len = 0U;
    assert(chat_build_stream_request_json(&hist, "新问题", "SYS", 512U, out, sizeof(out), &len));
    cJSON *root = cJSON_Parse(out);
    assert(root != NULL);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "stream")));
    const cJSON *thinking = cJSON_GetObjectItemCaseSensitive(root, "thinking");
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(thinking, "type")),
                  "disabled") == 0);
    assert(cJSON_GetObjectItemCaseSensitive(root, "response_format") == NULL);
    const cJSON *msgs = cJSON_GetObjectItemCaseSensitive(root, "messages");
    assert(cJSON_GetArraySize(msgs) == 4);
    const cJSON *asst = cJSON_GetArrayItem(msgs, 2);
    assert(strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(asst, "content")),
                  "上一回答") == 0);
    cJSON_Delete(root);
    printf("case 11: stream request OK\n");
}

int main(void)
{
    test_resample_dc();
    test_resample_ramp();
    test_resample_chunked();
    test_multipart();
    test_asr_parse();
    test_asr_status();
    test_tts_json();
    test_tts_content_type();
    test_tts_status();
    test_sse();
    test_stream_request();
    printf("test_voice_v2: ALL 11 CASES PASSED\n");
    return 0;
}
