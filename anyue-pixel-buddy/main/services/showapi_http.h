#pragma once

/*
 * ShowAPI 天气预报国际版（POST https://route.showapi.com/3540-1）HTTPS 客户端
 *
 * - 强制走 HTTPS + ESP-IDF CA Bundle 证书链与主机名校验。
 * - 严禁打印 AppKey、完整带鉴权 URL 或将秘钥写入日志。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHOWAPI_URL_MAX_LEN 256U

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
} showapi_http_result_t;

bool showapi_app_key_is_valid(const char *app_key);

bool showapi_http_build_url(const char *app_key,
                            double lon,
                            double lat,
                            char *out_url,
                            size_t out_cap);

bool showapi_http_build_redacted_url(double lon,
                                     double lat,
                                     char *out_url,
                                     size_t out_cap);

void showapi_redact_app_key(const char *input,
                            const char *app_key,
                            char *out,
                            size_t out_cap);

uint32_t showapi_http_parse_retry_after(const char *value);

#ifndef ANYUE_HOST_TEST
esp_err_t showapi_http_fetch_current(const char *app_key,
                                     double lon,
                                     double lat,
                                     char *out_json,
                                     size_t out_json_cap,
                                     size_t *out_json_len,
                                     showapi_http_result_t *out_res);
#endif

#ifdef __cplusplus
}
#endif
