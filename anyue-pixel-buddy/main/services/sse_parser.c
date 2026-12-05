#include "sse_parser.h"

#include <string.h>

static void dispatch(sse_parser_t *p)
{
    if (p->has_data) {
        p->data[p->data_len] = '\0';
        if (p->cb != NULL) {
            p->cb(p->data, p->data_len, p->ctx);
        }
    }
    p->data_len = 0U;
    p->has_data = false;
}

static void handle_line(sse_parser_t *p)
{
    p->line[p->line_len] = '\0';
    if (p->line_len == 0U) {
        dispatch(p);
        return;
    }
    if (p->line[0] == ':') {
        return; /* comment/keep-alive */
    }
    if (p->line_len >= 5U && strncmp(p->line, "data:", 5U) == 0) {
        const char *val = p->line + 5U;
        size_t val_len = p->line_len - 5U;
        if (val_len > 0U && *val == ' ') {
            val++;
            val_len--;
        }
        size_t room = sizeof(p->data) - p->data_len - 2U;
        if (val_len > room) {
            val_len = room;
        }
        if (p->has_data) {
            p->data[p->data_len++] = '\n';
        }
        memcpy(p->data + p->data_len, val, val_len);
        p->data_len += val_len;
        p->has_data = true;
    }
}

void sse_parser_init(sse_parser_t *p, sse_event_cb cb, void *ctx)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
    p->cb = cb;
    p->ctx = ctx;
}

void sse_parser_feed(sse_parser_t *p, const char *buf, size_t len)
{
    if (p == NULL || buf == NULL) {
        return;
    }
    for (size_t i = 0U; i < len; i++) {
        char c = buf[i];
        if (p->skip_lf) {
            p->skip_lf = false;
            if (c == '\n') {
                continue;
            }
        }
        if (c == '\r') {
            handle_line(p);
            p->line_len = 0U;
            p->skip_lf = true;
            continue;
        }
        if (c == '\n') {
            handle_line(p);
            p->line_len = 0U;
            continue;
        }
        if (p->line_len + 1U < sizeof(p->line)) {
            p->line[p->line_len++] = c;
        }
    }
}
