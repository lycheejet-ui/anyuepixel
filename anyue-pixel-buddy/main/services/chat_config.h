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

/* 多轮上下文：最多 4 组 user/assistant 对，仅存 RAM */
#define CHAT_HISTORY_TURNS         4U
#define CHAT_MAX_USER_BYTES        384U    /* 约 128 个汉字 */
#define CHAT_MAX_SUMMARY_BYTES     192U    /* 约 64 个汉字，屏幕 2–3 行 */
#define CHAT_MAX_FULL_ANSWER_BYTES 768U    /* 约 256 个汉字，供 V3 TTS 使用 */
#define CHAT_MAX_ERROR_BYTES       96U

/* 传输上限
 * 说明：ESP-IDF esp_http_client 只提供单一网络超时，无法分别设置连接与读取超时，
 * 因此统一使用 45 s；DNS/TCP 连接阶段同样受该上限约束。 */
#define CHAT_MAX_REQUEST_BYTES     (8U * 1024U)
#define CHAT_MAX_RESPONSE_BYTES    (32U * 1024U)
#define CHAT_RESPONSE_TIMEOUT_MS   45000
#define CHAT_MAX_TRANSIENT_RETRIES 1U

/* 屏幕摘要建议上限（字符数，仅用于派生摘要时的截断目标） */
#define CHAT_SUMMARY_TARGET_CHARS  40U

/* 系统提示词：集中维护，修改人格只需改此处 */
extern const char k_chat_system_prompt[];

#ifdef __cplusplus
}
#endif
