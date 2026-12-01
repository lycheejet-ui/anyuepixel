#pragma once

/*
 * 笑虾虾语音助手纯 C 业务逻辑（无平台 / LVGL 依赖，可主机侧单元测试）
 *
 * - 16 kHz / 16-bit / 单声道 WAV 头封装与解析（严格校验 PCM 格式与边界）。
 * - /v1/assistant/turn 结构化响应解析（display_title / display_summary / tts_url / 白名单 actions）。
 * - 五+一状态机决策与友好零错误码文案映射。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VOICE_SAMPLE_RATE         16000U
#define VOICE_CHANNELS            1U
#define VOICE_BITS_PER_SAMPLE     16U
#define VOICE_WAV_HEADER_BYTES    44U
#define VOICE_MAX_RECORD_SEC      8U
#define VOICE_MIN_RECORD_SAMPLES  5600U   /* 350 ms 最小有效语音 */
#define VOICE_MAX_RECORD_SAMPLES  (VOICE_SAMPLE_RATE * VOICE_MAX_RECORD_SEC)
#define VOICE_MAX_TTS_BYTES       (512U * 1024U)
#define VOICE_MAX_BODY_BYTES      (8U * 1024U)

typedef enum {
    VOICE_STATE_IDLE = 0,
    VOICE_STATE_LISTENING,
    VOICE_STATE_THINKING,
    VOICE_STATE_SPEAKING,
    VOICE_STATE_SUCCESS,
    VOICE_STATE_ERROR,
} voice_state_t;

typedef enum {
    VOICE_ERR_NONE = 0,
    VOICE_ERR_MIC_UNAVAILABLE,
    VOICE_ERR_OFFLINE,
    VOICE_ERR_UNCONFIGURED,
    VOICE_ERR_TOO_SHORT,
    VOICE_ERR_NETWORK,
    VOICE_ERR_EMPTY_ASR,
    VOICE_ERR_TTS_UNAVAILABLE,
} voice_err_t;

typedef enum {
    VOICE_ACTION_NONE = 0,
    VOICE_ACTION_TODO_CREATE,
    VOICE_ACTION_REMINDER_CREATE,
    VOICE_ACTION_NOTE_CREATE,
} voice_action_type_t;

typedef struct {
    char display_title[64];
    char display_summary[192];
    char intent_status[24];
    char reply_text[256];
    char tts_url[256];
    bool has_tts;
    bool has_pending_action;
    voice_action_type_t pending_action_type;
    char pending_action_title[64];
} voice_turn_response_t;

typedef struct {
    voice_state_t state;
    voice_err_t err;
    bool tts_failed;
    uint16_t live_rms;
    char display_title[64];
    char display_summary[192];
    bool has_pending_action;
    voice_action_type_t pending_action_type;
    char pending_action_title[64];
    uint32_t state_seq;
} voice_snapshot_t;

size_t voice_wav_write_header(uint8_t *out_hdr,
                              size_t hdr_cap,
                              uint32_t sample_rate,
                              uint16_t channels,
                              uint16_t bits_per_sample,
                              uint32_t pcm_bytes);

bool voice_wav_parse_mono_16k(const uint8_t *wav,
                              size_t wav_len,
                              const int16_t **out_pcm,
                              size_t *out_samples);

voice_action_type_t voice_action_from_string(const char *type_str);
const char *voice_action_label(voice_action_type_t type);

bool voice_parse_turn_json(const char *body, size_t body_len, voice_turn_response_t *out);

const char *voice_friendly_error_text(voice_err_t err);
voice_state_t voice_state_after_turn(const voice_turn_response_t *resp, bool has_playable_tts);

#ifdef __cplusplus
}
#endif
