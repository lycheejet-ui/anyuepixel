#pragma once

#include "FreeRTOS.h"

typedef void *SemaphoreHandle_t;

static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { return (void *)0x1; }
static inline BaseType_t xSemaphoreTake(SemaphoreHandle_t h, TickType_t t)
{
    (void)h;
    (void)t;
    return pdTRUE;
}
static inline BaseType_t xSemaphoreGive(SemaphoreHandle_t h)
{
    (void)h;
    return pdTRUE;
}
