#pragma once

/*
 * DeepSeek Chat Completions 流式客户端（SSE）
 *
 * 只负责 HTTP + SSE 解析与增量回调；历史提交由 chat_service 负责。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_delta)(const char *text, size_t len, void *ctx);
    void (*on_done)(const char *full, size_t len, void *ctx);
    void (*on_error)(int http_status, void *ctx);
} chat_stream_cb_t;

/**
 * @brief 发送已构建好的 JSON 请求并读取 SSE
 *
 * @param json_body  完整请求 JSON
 * @param body_len   长度
 * @param cb         回调（可为 NULL 字段）
 * @param ctx        回调上下文
 * @param stop       中断标志
 * @param full       完整回答缓冲（调用方提供）
 * @param full_cap   容量
 * @param full_len   实际长度
 * @param http_status 输出 HTTP 状态
 */
esp_err_t deepseek_chat_stream(const char *json_body, size_t body_len,
                               const chat_stream_cb_t *cb, void *ctx,
                               volatile bool *stop,
                               char *full, size_t full_cap, size_t *full_len,
                               int *http_status);

#ifdef __cplusplus
}
#endif
