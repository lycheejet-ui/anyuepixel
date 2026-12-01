/*
 * 笑虾虾语音助手纯 C 业务逻辑实现
 */

#include "voice_logic.h"

#include <stdio.h>
#include <string.h>

#include "json_util.h"

static void write_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void write_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

size_t voice_wav_write_header(uint8_t *out_hdr,
                              size_t hdr_cap,
                              uint32_t sample_rate,
                              uint16_t channels,
                              uint16_t bits_per_sample,
                              uint32_t pcm_bytes)
{
    if (out_hdr == NULL || hdr_cap < VOICE_WAV_HEADER_BYTES ||
        sample_rate == 0U || channels == 0U || (bits_per_sample % 8U) != 0U) {
        return 0U;
    }

    uint16_t block_align = (uint16_t)(channels * (bits_per_sample / 8U));
    uint32_t byte_rate = sample_rate * (uint32_t)block_align;

    memcpy(out_hdr + 0, "RIFF", 4);
    write_u32_le(out_hdr + 4, 36U + pcm_bytes);
    memcpy(out_hdr + 8, "WAVE", 4);

    memcpy(out_hdr + 12, "fmt ", 4);
    write_u32_le(out_hdr + 16, 16U);
    write_u16_le(out_hdr + 20, 1U); /* PCM */
    write_u16_le(out_hdr + 22, channels);
    write_u32_le(out_hdr + 24, sample_rate);
    write_u32_le(out_hdr + 28, byte_rate);
    write_u16_le(out_hdr + 32, block_align);
    write_u16_le(out_hdr + 34, bits_per_sample);

    memcpy(out_hdr + 36, "data", 4);
    write_u32_le(out_hdr + 40, pcm_bytes);

    return VOICE_WAV_HEADER_BYTES;
}

bool voice_wav_parse_mono_16k(const uint8_t *wav,
                              size_t wav_len,
                              const int16_t **out_pcm,
                              size_t *out_samples)
{
    if (wav == NULL || wav_len < VOICE_WAV_HEADER_BYTES ||
        out_pcm == NULL || out_samples == NULL) {
        return false;
    }
    if (memcmp(wav, "RIFF", 4) != 0 || memcmp(wav + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool got_fmt = false;
    bool got_data = false;
    const uint8_t *data_ptr = NULL;
    uint32_t data_bytes = 0U;

    size_t pos = 12U;
    while (pos + 8U <= wav_len) {
        const uint8_t *chunk_id = wav + pos;
        uint32_t chunk_sz = read_u32_le(wav + pos + 4U);
        pos += 8U;

        if ((size_t)chunk_sz > (wav_len - pos)) {
            return false;
        }

        if (memcmp(chunk_id, "fmt ", 4) == 0) {
            if (chunk_sz < 16U) {
                return false;
            }
            uint16_t fmt_tag = read_u16_le(wav + pos);
            uint16_t channels = read_u16_le(wav + pos + 2U);
            uint32_t sample_rate = read_u32_le(wav + pos + 4U);
            uint16_t bits = read_u16_le(wav + pos + 14U);
            if (fmt_tag != 1U || channels != VOICE_CHANNELS ||
                sample_rate != VOICE_SAMPLE_RATE || bits != VOICE_BITS_PER_SAMPLE) {
                return false;
            }
            got_fmt = true;
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            if (chunk_sz < 2U || (chunk_sz & 1U) != 0U) {
                return false;
            }
            data_ptr = wav + pos;
            data_bytes = chunk_sz;
            got_data = true;
            break;
        }

        pos += (size_t)chunk_sz;
        if ((chunk_sz & 1U) != 0U && pos < wav_len) {
            pos++;
        }
    }

    if (!got_fmt || !got_data || data_ptr == NULL || (((uintptr_t)data_ptr & 1U) != 0U)) {
        return false;
    }

    *out_pcm = (const int16_t *)(const void *)data_ptr;
    *out_samples = (size_t)(data_bytes / sizeof(int16_t));
    return true;
}

voice_action_type_t voice_action_from_string(const char *type_str)
{
    if (type_str == NULL) {
        return VOICE_ACTION_NONE;
    }
    if (strcmp(type_str, "todo_create") == 0) {
        return VOICE_ACTION_TODO_CREATE;
    }
    if (strcmp(type_str, "reminder_create") == 0) {
        return VOICE_ACTION_REMINDER_CREATE;
    }
    if (strcmp(type_str, "note_create") == 0) {
        return VOICE_ACTION_NOTE_CREATE;
    }
    return VOICE_ACTION_NONE;
}

const char *voice_action_label(voice_action_type_t type)
{
    switch (type) {
    case VOICE_ACTION_TODO_CREATE:     return "新建待办";
    case VOICE_ACTION_REMINDER_CREATE: return "新建提醒";
    case VOICE_ACTION_NOTE_CREATE:     return "保存便签";
    case VOICE_ACTION_NONE:
    default:                           return "";
    }
}

static bool get_optional_utf8_string(const cJSON *obj, const char *key,
                                     char *out, size_t out_size, bool *out_present)
{
    if (out_present != NULL) {
        *out_present = false;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (item == NULL) {
        out[0] = '\0';
        return true;
    }
    if (out_present != NULL) {
        *out_present = true;
    }
    return json_util_get_string(obj, key, out, out_size, true);
}

bool voice_parse_turn_json(const char *body, size_t body_len, voice_turn_response_t *out)
{
    if (out == NULL) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, VOICE_MAX_BODY_BYTES);
    if (root == NULL) {
        return false;
    }

    voice_turn_response_t parsed = {0};
    bool has_title = false;
    bool has_summary = false;
    bool has_status = false;
    bool has_reply = false;
    bool has_tts_url = false;

    bool ok = get_optional_utf8_string(root, "display_title",
                                       parsed.display_title, sizeof(parsed.display_title), &has_title) &&
              get_optional_utf8_string(root, "display_summary",
                                       parsed.display_summary, sizeof(parsed.display_summary), &has_summary) &&
              get_optional_utf8_string(root, "intent_status",
                                       parsed.intent_status, sizeof(parsed.intent_status), &has_status) &&
              get_optional_utf8_string(root, "reply_text",
                                       parsed.reply_text, sizeof(parsed.reply_text), &has_reply) &&
              get_optional_utf8_string(root, "tts_url",
                                       parsed.tts_url, sizeof(parsed.tts_url), &has_tts_url);

    if (ok && (!has_title && !has_reply)) {
        ok = false;
    }

    if (ok && parsed.display_title[0] == '\0' && parsed.reply_text[0] != '\0') {
        snprintf(parsed.display_title, sizeof(parsed.display_title), "%s", "笑虾虾说");
    }
    if (ok && parsed.display_summary[0] == '\0' && parsed.reply_text[0] != '\0') {
        snprintf(parsed.display_summary, sizeof(parsed.display_summary), "%s", parsed.reply_text);
    }

    if (ok && parsed.tts_url[0] != '\0') {
        if (strncmp(parsed.tts_url, "https://", 8) != 0) {
            ok = false;
        } else {
            parsed.has_tts = true;
        }
    }

    if (ok) {
        const cJSON *actions = cJSON_GetObjectItemCaseSensitive(root, "actions");
        if (actions != NULL) {
            if (!cJSON_IsArray(actions)) {
                ok = false;
            } else {
                const cJSON *item = NULL;
                cJSON_ArrayForEach(item, actions) {
                    if (!cJSON_IsObject(item)) {
                        continue;
                    }
                    char type_str[32] = {0};
                    char status_str[32] = {0};
                    if (!json_util_get_string(item, "type", type_str, sizeof(type_str), false) ||
                        !json_util_get_string(item, "status", status_str, sizeof(status_str), false)) {
                        continue;
                    }
                    voice_action_type_t act_type = voice_action_from_string(type_str);
                    if (act_type != VOICE_ACTION_NONE &&
                        strcmp(status_str, "pending_confirmation") == 0) {
                        parsed.has_pending_action = true;
                        parsed.pending_action_type = act_type;
                        const cJSON *payload = cJSON_GetObjectItemCaseSensitive(item, "payload");
                        if (payload != NULL && cJSON_IsObject(payload)) {
                            (void)json_util_get_string(payload, "title",
                                                       parsed.pending_action_title,
                                                       sizeof(parsed.pending_action_title),
                                                       false);
                        }
                        if (parsed.pending_action_title[0] == '\0') {
                            snprintf(parsed.pending_action_title,
                                     sizeof(parsed.pending_action_title),
                                     "%s", voice_action_label(act_type));
                        }
                        break;
                    }
                }
            }
        }
    }

    cJSON_Delete(root);

    if (!ok) {
        return false;
    }

    *out = parsed;
    return true;
}

const char *voice_friendly_error_text(voice_err_t err)
{
    switch (err) {
    case VOICE_ERR_MIC_UNAVAILABLE:  return "麦克风不可用";
    case VOICE_ERR_OFFLINE:          return "网络开小差了";
    case VOICE_ERR_UNCONFIGURED:     return "语音助手尚未配置";
    case VOICE_ERR_TOO_SHORT:        return "没听清，再说一次";
    case VOICE_ERR_EMPTY_ASR:        return "没听清，再说一次";
    case VOICE_ERR_TTS_UNAVAILABLE:  return "语音播报不可用";
    case VOICE_ERR_NETWORK:
    default:                         return "再试一次吧";
    }
}

voice_state_t voice_state_after_turn(const voice_turn_response_t *resp, bool has_playable_tts)
{
    if (resp == NULL) {
        return VOICE_STATE_ERROR;
    }
    if (has_playable_tts) {
        return VOICE_STATE_SPEAKING;
    }
    if (strcmp(resp->intent_status, "success") == 0 || resp->has_pending_action) {
        return VOICE_STATE_SUCCESS;
    }
    if (strcmp(resp->intent_status, "error") == 0) {
        return VOICE_STATE_ERROR;
    }
    return VOICE_STATE_SPEAKING;
}
