#pragma once

#include <stdint.h>
#include "esp_err.h"

typedef const char *esp_event_base_t;
typedef void *esp_event_handler_instance_t;
typedef void (*esp_event_handler_t)(void *arg, esp_event_base_t base, int32_t id, void *data);

#define ESP_EVENT_DECLARE_BASE(id) extern esp_event_base_t id

static inline esp_err_t esp_event_handler_instance_register(esp_event_base_t base,
                                                            int32_t id,
                                                            esp_event_handler_t cb,
                                                            void *arg,
                                                            esp_event_handler_instance_t *inst)
{
    (void)base;
    (void)id;
    (void)cb;
    (void)arg;
    if (inst) {
        *inst = (void *)0x1;
    }
    return ESP_OK;
}
