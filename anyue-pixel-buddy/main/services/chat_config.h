#pragma once

/*
 * DeepSeek Chat V1 集中配置
 *
 * - 仅存放端点、模型别名、限额与系统提示词，不含任何密钥。
 * - 真实密钥位于本地 deepseek_secrets.h（已被 .gitignore 忽略）。
 * - 所有长度均以 UTF-8 字节计，不是字符数。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CHAT_ENDPOINT              "https://api.deepseek.com/chat/completions"
#define CHAT_MODEL                 "deepseek-flash"
#define CHAT_MAX_TOKENS            384

/*
 * 关于 response_format 的重要约束（2026-12-05 实测）：
 * DeepSeek 官方 API 不允许 json_object 与 safety_check 同时出现，否则返回
 * 400: "response_format: only `text` is supported together with ... safety_check"。
 * 本工程优先满足内容安全要求，固定 safety_check=high，response_format 使用 text；
 * JSON 结构由系统提示词强约束，解析层仍严格校验并拒绝非 JSON 输出。
 */
#define CHAT_RESPONSE_FORMAT       "text"

/* 多轮上下文：最多 4 组 user/assistant 对，仅存 RAM */
#define CHAT_HISTORY_TURNS         4U
#define CHAT_MAX_USER_BYTES        384U    /* 约 128 个汉字 */
#define CHAT_MAX_SUMMARY_BYTES     192U    /* 约 64 个汉字，屏幕 2–3 行 */
#define CHAT_MAX_FULL_ANSWER_BYTES 768U    /* 约 256 个汉字，供 V3 TTS 使用 */
#define CHAT_MAX_ERROR_BYTES       96U

/* 传输上限
 * 说明：ESP-IDF esp_http_client 只提供单一网络超时，无法分别设置连接与读取超时，
 * 因此统一使用 45 s；DNS/TCP 连接阶段同样受该上限约束。 */
#define CHAT_MAX_REQUEST_BYTES     (12U * 1024U)
#define CHAT_MAX_RESPONSE_BYTES    (32U * 1024U)
#define CHAT_RESPONSE_TIMEOUT_MS   45000
#define CHAT_MAX_TRANSIENT_RETRIES 1U

/* 屏幕摘要建议上限（字符数，仅用于派生摘要时的截断目标） */
#define CHAT_SUMMARY_TARGET_CHARS  40U

/* 系统提示词：集中维护，修改人格只需改此处 */
extern const char k_chat_system_prompt[];

/* 语音流式路径的纯文本提示词（不要求 JSON） */
extern const char k_chat_voice_stream_prompt[];

typedef enum {
    CHAT_LANG_CANTONESE = 0,
    CHAT_LANG_MANDARIN = 1,
} chat_lang_t;

/** 设置助手回复语言（影响 system prompt 的语言指令） */
void chat_set_language(chat_lang_t lang);
chat_lang_t chat_get_language(void);

/** 当前语言对应的 system prompt 追加指令 */
const char *chat_language_directive(void);

void chat_set_model(const char *model);
const char *chat_get_model(void);

#ifdef __cplusplus
}
#endif
