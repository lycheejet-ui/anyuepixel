#pragma once

/*
 * 极简 SSE 解析器（纯 C，可主机测试）
 *
 * - 支持 \n 与 \r\n；
 * - 一条事件可跨多次 feed；
 * - 一次 feed 可含多条事件；
 * - 多行 data: 以 \n 拼接；
 * - 空行触发回调。
 */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*sse_event_cb)(const char *data, size_t len, void *ctx);

typedef struct {
    char line[512];
    size_t line_len;
    char data[2048];
    size_t data_len;
    bool has_data;
    bool skip_lf;
    sse_event_cb cb;
    void *ctx;
} sse_parser_t;

void sse_parser_init(sse_parser_t *p, sse_event_cb cb, void *ctx);
void sse_parser_feed(sse_parser_t *p, const char *buf, size_t len);

#ifdef __cplusplus
}
#endif
