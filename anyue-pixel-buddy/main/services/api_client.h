#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define API_CLIENT_URL_MAX      128
#define API_CLIENT_TOKEN_MAX    128
#define API_CLIENT_MAX_JSON_BODY (8U * 1024U)

/**
 * @brief 客户端配置
 */
typedef struct {
    char base_url[API_CLIENT_URL_MAX];     /*!< 必须是 https:// 开头 */
    char device_token[API_CLIENT_TOKEN_MAX]; /*!< 可选设备鉴权 Bearer Token，绝不打印日志 */
    uint32_t timeout_ms;                   /*!< 单次请求超时 */
    uint8_t max_attempts;                  /*!< 总尝试次数（含首次），1 表示不重试 */
    uint32_t retry_delay_ms;               /*!< 首次重试前的等待，之后线性退避 */
} api_client_config_t;

/**
 * @brief 单次调用结果
 */
typedef struct {
    int http_status;   /*!< HTTP 状态码，0 表示未拿到响应 */
    int body_len;      /*!< 写入缓冲的响应体长度（不含结尾 NUL） */
    uint8_t attempts;  /*!< 实际尝试次数 */
    bool truncated;    /*!< 响应体超过调用方缓冲被截断 */
    bool tls_error;    /*!< TLS 握手或证书校验异常 */
} api_client_result_t;

/**
 * @brief 初始化客户端
 *
 * 强制要求 https:// 前缀：设备只允许访问自建 HTTPS 网关。
 * 传入空 base_url 表示「后端未配置」，后续调用会返回 ESP_ERR_INVALID_STATE。
 */
esp_err_t api_client_init(const api_client_config_t *cfg);

/**
 * @brief 后端是否已配置
 */
bool api_client_is_configured(void);

/**
 * @brief 读取当前 base_url（未配置时为空串）
 */
const char *api_client_base_url(void);

/**
 * @brief 发起 GET 请求
 *
 * @note 内部包含同步 HTTP 交互与退避等待，**只能在后台任务中调用**，禁止在 UI 任务调用。
 * @param resp 响应体输出缓冲，超长部分会被截断并保持 NUL 结尾
 */
esp_err_t api_client_get(const char *path, char *resp, size_t resp_size, api_client_result_t *result);

/**
 * @brief 发起 POST 请求（JSON）
 *
 * @note 同上，只能在后台任务中调用。
 */
esp_err_t api_client_post(const char *path, const char *json_body,
                          char *resp, size_t resp_size, api_client_result_t *result);

/**
 * @brief 发送裸二进制 POST 请求（例如 audio/wav），接收 UTF-8 JSON 响应
 *
 * @note 只能在后台任务中调用；不自动重试以避免语音动作重复触发。
 */
esp_err_t api_client_post_binary(const char *path, const char *content_type,
                                 const uint8_t *body, size_t body_len,
                                 char *resp, size_t resp_size,
                                 api_client_result_t *result);

/**
 * @brief 通过完整 https:// URL 下载二进制资源（如 TTS WAV 音频）
 *
 * @note 强制校验 https:// 前缀与 CA Bundle；只能在后台任务中调用。
 */
esp_err_t api_client_download_url(const char *https_url,
                                  uint8_t *out_buf, size_t max_bytes,
                                  size_t *out_len, api_client_result_t *result);

#ifdef __cplusplus
}
#endif
