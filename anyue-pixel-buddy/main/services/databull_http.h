#pragma once

/*
 * DataBull 股票/指数实时 Tick（GET https://api.databull.cn/cn/stock/tick）HTTPS 客户端
 *
 * - 强制走 HTTPS + ESP-IDF CA Bundle 证书链与主机名校验，禁止跳过 TLS 验证。
 * - 使用 Authorization: Bearer {DATABULL_API_TOKEN} Header 鉴权，禁止将 Token 放入 URL。
 * - 严禁在任何日志中打印 Token 或完整 Authorization 请求头。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DATABULL_URL_MAX_LEN         192U
#define DATABULL_AUTH_HEADER_MAX_LEN 320U

typedef struct {
    int http_status;
    size_t raw_bytes;
    size_t json_bytes;
    bool truncated;
    bool tls_error;
    bool cert_error;
    bool is_gzip;
    bool gzip_error;
    uint32_t retry_after_sec;
} databull_http_result_t;

bool databull_token_is_valid(const char *token);

bool databull_symbol_is_valid(const char *symbol);

bool databull_tick_type_is_valid(const char *tick_type);

bool databull_http_build_url(const char *symbol,
                             const char *tick_type,
                             char *out_url,
                             size_t out_cap);

bool databull_http_build_auth_header(const char *token,
                                     char *out_hdr,
                                     size_t out_cap);

void databull_redact_token(const char *input,
                           const char *token,
                           char *out,
                           size_t out_cap);

uint32_t databull_http_parse_retry_after(const char *value);

#ifndef ANYUE_HOST_TEST
esp_err_t databull_http_fetch_tick(const char *token,
                                   const char *symbol,
                                   const char *tick_type,
                                   char *out_json,
                                   size_t out_json_cap,
                                   size_t *out_json_len,
                                   databull_http_result_t *out_res);
#endif

#ifdef __cplusplus
}
#endif
