#pragma once

/*
 * DeepSeek Chat Completions HTTPS 传输层（非流式）
 *
 * - 固定端点 https://api.deepseek.com/chat/completions，强制 CA Bundle 校验；
 * - 只在后台任务调用，禁止在 LVGL UI 任务内调用；
 * - 密钥只经 Authorization 头传输，绝不打印、绝不拼进 URL。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int http_status;    /*!< 0 表示未拿到响应 */
    int body_len;       /*!< 写入缓冲的字节数（不含结尾 NUL） */
    bool truncated;     /*!< 响应超过缓冲上限 */
    bool tls_error;     /*!< TLS 握手或证书校验失败 */
    uint8_t attempts;   /*!< 实际尝试次数（含一次有界重试） */
} deepseek_http_result_t;

/**
 * @brief 密钥是否已配置（非空且无空白字符）
 */
bool deepseek_client_is_configured(void);

/**
 * @brief 发送一次非流式 chat/completions 请求
 *
 * @param request_json 已序列化的请求体（UTF-8）
 * @param request_len  请求体字节数
 * @param resp         响应缓冲（建议 PSRAM，>= CHAT_MAX_RESPONSE_BYTES）
 * @param resp_cap     缓冲容量
 * @param result       输出：状态码、长度、截断与重试信息
 *
 * @return ESP_OK 表示 HTTP 交互完成（状态码可能非 2xx）；
 *         ESP_ERR_INVALID_STATE 未配置；ESP_ERR_TIMEOUT 超时；ESP_FAIL 网络/TLS 失败。
 */
esp_err_t deepseek_client_post_chat(const char *request_json,
                                    size_t request_len,
                                    char *resp,
                                    size_t resp_cap,
                                    deepseek_http_result_t *result);

#ifdef __cplusplus
}
#endif
