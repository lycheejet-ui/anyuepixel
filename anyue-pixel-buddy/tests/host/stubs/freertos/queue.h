#pragma once

#include "FreeRTOS.h"

typedef void *QueueHandle_t;

static inline QueueHandle_t xQueueCreate(uint32_t len, uint32_t item_sz)
{
    (void)len;
    (void)item_sz;
    return (void *)0x1;
}

static inline BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t tout)
{
    (void)q;
    (void)item;
    (void)tout;
    return pdTRUE;
}

static inline BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t tout)
{
    (void)q;
    (void)item;
    (void)tout;
    return pdFALSE;
}
