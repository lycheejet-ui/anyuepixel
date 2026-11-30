#pragma once

#include <stdint.h>
#include "esp_err.h"

typedef void *esp_timer_handle_t;
typedef void (*esp_timer_cb_t)(void *arg);

typedef enum {
    ESP_TIMER_TASK = 0,
} esp_timer_dispatch_t;

typedef struct {
    esp_timer_cb_t callback;
    void *arg;
    esp_timer_dispatch_t dispatch_method;
    const char *name;
    bool skip_unhandled_events;
} esp_timer_create_args_t;

static inline esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    (void)args;
    if (out) {
        *out = (void *)0x1;
    }
    return ESP_OK;
}

static inline esp_err_t esp_timer_stop(esp_timer_handle_t h)
{
    (void)h;
    return ESP_OK;
}

static inline esp_err_t esp_timer_start_once(esp_timer_handle_t h, uint64_t us)
{
    (void)h;
    (void)us;
    return ESP_OK;
}
