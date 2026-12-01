#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "voice_logic.h"

static void test_wav_header_and_parser(void)
{
    uint8_t wav[44 + 8 + 16] = {0};
    int16_t samples_in[4] = { 100, -200, 32767, -32768 };

    assert(voice_wav_write_header(wav, sizeof(wav), 16000U, 1U, 16U, sizeof(samples_in)) == 44U);
    memcpy(wav + 44, samples_in, sizeof(samples_in));

    const int16_t *pcm = NULL;
    size_t count = 0U;
    assert(voice_wav_parse_mono_16k(wav, 44U + sizeof(samples_in), &pcm, &count));
    assert(count == 4U);
    assert(pcm[0] == 100 && pcm[1] == -200 && pcm[2] == 32767 && pcm[3] == -32768);

    /* 带附加 LIST chunk 的规范 WAV 同样能跳过非 data 块正确定位 */
    uint8_t wav2[12 + 24 + 12 + 8 + 4] = {0};
    memcpy(wav2, "RIFF", 4);
    uint32_t total = (uint32_t)(sizeof(wav2) - 8U);
    wav2[4] = (uint8_t)(total & 0xFFU);
    wav2[5] = (uint8_t)((total >> 8) & 0xFFU);
    memcpy(wav2 + 8, "WAVE", 4);
    /* fmt */
    uint8_t std_hdr[44];
    assert(voice_wav_write_header(std_hdr, sizeof(std_hdr), 16000U, 1U, 16U, 4U) == 44U);
    memcpy(wav2 + 12, std_hdr + 12, 24);
    /* LIST chunk (4B payload) */
    memcpy(wav2 + 36, "LIST", 4);
    wav2[40] = 4U;
    /* data chunk */
    memcpy(wav2 + 48, "data", 4);
    wav2[52] = 4U;
    wav2[56] = 0x34U;
    wav2[57] = 0x12U;
    wav2[58] = 0x00U;
    wav2[59] = 0x80U;
    assert(voice_wav_parse_mono_16k(wav2, sizeof(wav2), &pcm, &count));
    assert(count == 2U && pcm[0] == 0x1234 && pcm[1] == (int16_t)-32768);

    /* 双声道或非 16 kHz 拒绝 */
    assert(voice_wav_write_header(std_hdr, sizeof(std_hdr), 16000U, 2U, 16U, 4U) == 44U);
    assert(!voice_wav_parse_mono_16k(wav, 12U, &pcm, &count));
    uint8_t bad_rate[48] = {0};
    assert(voice_wav_write_header(bad_rate, sizeof(bad_rate), 8000U, 1U, 16U, 4U) == 44U);
    assert(!voice_wav_parse_mono_16k(bad_rate, sizeof(bad_rate), &pcm, &count));
}

static void test_turn_json_and_action_allowlist(void)
{
    const char *ok_action =
        "{"
        "  \"display_title\": \"提醒已设置\","
        "  \"display_summary\": \"明早 08:30 · 喝早茶\","
        "  \"intent_status\": \"success\","
        "  \"reply_text\": \"好的，已经帮你设好明天早上八点半喝早茶的提醒啦。\","
        "  \"actions\": ["
        "    {\"type\": \"todo_create\", \"status\": \"pending_confirmation\", \"payload\": {\"title\": \"喝早茶\"}}"
        "  ],"
        "  \"tts_url\": \"https://api.example.com/v1/tts/8f2c1a.wav\""
        "}";

    voice_turn_response_t resp = {0};
    assert(voice_parse_turn_json(ok_action, strlen(ok_action), &resp));
    assert(strcmp(resp.display_title, "提醒已设置") == 0);
    assert(strcmp(resp.display_summary, "明早 08:30 · 喝早茶") == 0);
    assert(resp.has_tts && strcmp(resp.tts_url, "https://api.example.com/v1/tts/8f2c1a.wav") == 0);
    assert(resp.has_pending_action && resp.pending_action_type == VOICE_ACTION_TODO_CREATE);
    assert(strcmp(resp.pending_action_title, "喝早茶") == 0);
    assert(voice_state_after_turn(&resp, true) == VOICE_STATE_SPEAKING);
    assert(voice_state_after_turn(&resp, false) == VOICE_STATE_SUCCESS);

    /* 非白名单 action 必须忽略；无 tts_url 时 has_tts == false */
    const char *unknown_act =
        "{"
        "  \"display_title\": \"今日天气\","
        "  \"display_summary\": \"广州多云 20°~26°\","
        "  \"actions\": [{\"type\": \"shell_exec\", \"status\": \"pending_confirmation\"}]"
        "}";
    assert(voice_parse_turn_json(unknown_act, strlen(unknown_act), &resp));
    assert(!resp.has_pending_action);
    assert(!resp.has_tts);

    /* 非 https 的 tts_url 拒绝 */
    const char *http_tts =
        "{\"display_title\":\"Hi\",\"reply_text\":\"Hello\",\"tts_url\":\"http://bad/a.wav\"}";
    assert(!voice_parse_turn_json(http_tts, strlen(http_tts), &resp));

    /* 无 title 且无 reply_text 拒绝 */
    const char *empty = "{\"intent_status\":\"success\"}";
    assert(!voice_parse_turn_json(empty, strlen(empty), &resp));
}

static void test_friendly_errors(void)
{
    assert(strcmp(voice_friendly_error_text(VOICE_ERR_MIC_UNAVAILABLE), "麦克风不可用") == 0);
    assert(strcmp(voice_friendly_error_text(VOICE_ERR_OFFLINE), "网络开小差了") == 0);
    assert(strcmp(voice_friendly_error_text(VOICE_ERR_TOO_SHORT), "没听清，再说一次") == 0);
    assert(strcmp(voice_friendly_error_text(VOICE_ERR_TTS_UNAVAILABLE), "语音播报不可用") == 0);
}

int main(void)
{
    test_wav_header_and_parser();
    test_turn_json_and_action_allowlist();
    test_friendly_errors();
    printf("test_voice_stage5: ALL PASSED\n");
    return 0;
}
