#pragma once

/*
 * DeepSeek Chat V1 纯 C 协议逻辑（无 FreeRTOS / ESP-IDF 依赖，可主机侧单元测试）
 *
 * 负责：
 *  - 组装 POST /chat/completions 请求 JSON（含系统提示词与多轮上下文）
 *  - 解析非流式响应信封、choices[].message.content 内层 JSON、usage 与拒答
 *  - HTTP 状态码 → 助手状态映射
 *  - UTF-8 安全截断
 *
 * 不负责：HTTPS 传输（deepseek_client）、任务调度（chat_service）。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "chat_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHAT_STATE_NOT_CONFIGURED = 0,
    CHAT_STATE_WAITING_FOR_WIFI,
    CHAT_STATE_IDLE,
    CHAT_STATE_CONNECTING,
    CHAT_STATE_THINKING,
    CHAT_STATE_SUCCESS,
    CHAT_STATE_ERROR,
    CHAT_STATE_RATE_LIMITED,
    CHAT_STATE_INSUFFICIENT_BALANCE,
    CHAT_STATE_AUTH_ERROR,
    CHAT_STATE_PERMISSION_ERROR,
    CHAT_STATE_PARSE_ERROR,
    CHAT_STATE_CONTENT_FILTERED,
    CHAT_STATE_CANCELLED,
} chat_state_t;

typedef struct {
    uint32_t prompt_tokens;
    uint32_t completion_tokens;
    uint32_t total_tokens;
} chat_usage_t;

typedef struct {
    char user[CHAT_MAX_USER_BYTES];
    char summary[CHAT_MAX_SUMMARY_BYTES];
    char assistant[CHAT_MAX_FULL_ANSWER_BYTES];
} chat_turn_t;

typedef struct {
    chat_turn_t turns[CHAT_HISTORY_TURNS];
    size_t count; /* 0..CHAT_HISTORY_TURNS，按时间正序，turns[0] 最旧 */
} chat_history_t;

typedef struct {
    chat_state_t state;
    char screen_summary[CHAT_MAX_SUMMARY_BYTES];
    char full_answer[CHAT_MAX_FULL_ANSWER_BYTES];
    bool summary_derived; /* screen_summary 缺失时由 full_answer 截断派生 */
    chat_usage_t usage;
    int http_status;
} chat_result_t;

/* ---------------- 多轮上下文 ---------------- */

void chat_history_init(chat_history_t *hist);
void chat_history_clear(chat_history_t *hist);

/**
 * @brief 追加一轮问答（含屏幕摘要），满 4 轮时丢弃最旧一轮。
 *
 * 历史中的 assistant 消息会以 JSON 结构回填，避免模型在多轮后模仿纯文本、
 * 放弃 JSON 输出（实测纯文本历史第 3 轮起必失败）。
 */
bool chat_history_append_ex(chat_history_t *hist, const char *user,
                            const char *summary, const char *assistant);

/**
 * @brief 兼容入口：摘要缺省时由 assistant 文本代替。
 */
bool chat_history_append(chat_history_t *hist, const char *user, const char *assistant);

/**
 * @brief 组装完整请求体（system + 历史 + 本次 user）。
 *
 * 输出包含 model / messages / stream=false / thinking.disabled /
 * response_format.text / safety_check.high / max_tokens。
 * 任何字符串均经 cJSON 转义，禁止手工拼接。
 *
 * @return 成功 true 并写入 out_len；超出 out_cap 返回 false。
 */
bool chat_build_request_json(const chat_history_t *hist,
                             const char *user_text,
                             char *out, size_t out_cap, size_t *out_len);

/**
 * @brief 语音流式请求：stream=true、纯文本输出、显式关闭思考模式。
 *
 * 历史 assistant 以纯文本回填（流式输出不是 JSON，避免模型模仿 JSON）。
 */
bool chat_build_stream_request_json(const chat_history_t *hist, const char *user_text,
                                    const char *system_prompt, uint32_t max_tokens,
                                    char *out, size_t out_cap, size_t *out_len);

/* ---------------- 响应解析 ---------------- */

/**
 * @brief 解析非流式响应。
 *
 * 识别：error 对象、message.refusal、finish_reason=content_filter、
 * content 内层 JSON 的 screen_summary / full_answer、usage。
 * 解析失败时 out->state = CHAT_STATE_PARSE_ERROR，且不写入任何伪造内容。
 */
bool chat_parse_response(const char *body, size_t body_len, chat_result_t *out);

/**
 * @brief HTTP 状态码映射（结合响应体判断内容风控）。
 */
chat_state_t chat_state_from_http(int http_status, const char *body, size_t body_len);

/* ---------------- 文本工具 ---------------- */

/**
 * @brief 原地按 UTF-8 边界截断到不超过 max_bytes，绝不切断多字节字符。
 * @return 截断后的字节长度
 */
size_t chat_utf8_truncate(char *s, size_t max_bytes);

/**
 * @brief 统计 UTF-8 字符数（非法序列按单字节计）。
 */
size_t chat_utf8_char_count(const char *s);

/**
 * @brief 面向屏幕的短错误文案（不含错误码与上游原文）。
 */
const char *chat_state_text(chat_state_t state);

/**
 * @brief 状态英文名，仅用于串口诊断。
 */
const char *chat_state_name(chat_state_t state);

#ifdef __cplusplus
}
#endif
