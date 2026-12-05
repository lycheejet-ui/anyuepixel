#pragma once

/*
 * DeepSeek Chat V1 对话服务（FreeRTOS 后台任务）
 *
 * - 唯一入口：提交文本 → 组装多轮上下文 → 异步 HTTPS → 解析 → 发布快照；
 * - 会话历史仅存 RAM（最多 4 轮），重启即清空，绝不写 NVS/Flash；
 * - 同一时刻只允许一个在途请求；
 * - UI 只读轻量快照，不做网络与 JSON 操作。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "chat_protocol.h"
#include "deepseek_chat_stream.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    chat_state_t state;
    char screen_summary[CHAT_MAX_SUMMARY_BYTES];
    char full_answer[CHAT_MAX_FULL_ANSWER_BYTES];
    char last_summary[CHAT_MAX_SUMMARY_BYTES]; /* 上一次成功摘要，失败时保留 */
    chat_usage_t last_usage;
    chat_usage_t total_usage;
    int http_status;
    uint8_t history_turns;
    bool busy;
    uint32_t seq;
} chat_snapshot_t;

esp_err_t chat_service_init(void);

/**
 * @brief 提交一条用户文本（非阻塞）
 *
 * @return ESP_OK 已入队；ESP_ERR_INVALID_STATE 已有在途请求；
 *         ESP_ERR_INVALID_ARG 文本为空/超长；ESP_ERR_NO_MEM 队列满。
 */
esp_err_t chat_service_submit_text(const char *text);

/**
 * @brief 流式提交（语音路径）：SSE 增量回调，成功后一次性提交历史。
 *
 * 阻塞直到完成/失败/取消；调用方应在后台任务使用。
 */
esp_err_t chat_service_send_streaming(const char *text, const chat_stream_cb_t *cb,
                                      void *ctx, volatile bool *stop);

/** @brief 取消当前请求（丢弃结果，清空待处理队列） */
void chat_service_cancel(void);

/** @brief 清空多轮上下文（不影响当前在途请求） */
void chat_service_clear_conversation(void);

void chat_service_get_snapshot(chat_snapshot_t *out);

bool chat_service_is_configured(void);

#ifdef __cplusplus
}
#endif
