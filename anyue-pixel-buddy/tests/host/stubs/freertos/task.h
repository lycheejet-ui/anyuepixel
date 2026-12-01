#pragma once

#include "FreeRTOS.h"

typedef void (*TaskFunction_t)(void *);
typedef void *TaskHandle_t;

static inline BaseType_t xTaskCreate(TaskFunction_t fn, const char *name,
                                     uint32_t stack, void *arg, uint32_t prio,
                                     TaskHandle_t *out)
{
    (void)fn;
    (void)name;
    (void)stack;
    (void)arg;
    (void)prio;
    (void)out;
    return pdPASS;
}
