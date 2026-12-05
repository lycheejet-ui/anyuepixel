#include "pcm_ring.h"

#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

esp_err_t pcm_ring_init(pcm_ring_t *r, size_t cap)
{
    if (r == NULL || cap < 4096U) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(r, 0, sizeof(*r));
    r->buf = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (r->buf == NULL) {
        r->buf = (uint8_t *)malloc(cap);
    }
    if (r->buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    r->cap = cap;
    r->lock = xSemaphoreCreateMutex();
    r->data_sem = xSemaphoreCreateBinary();
    if (r->lock == NULL || r->data_sem == NULL) {
        pcm_ring_deinit(r);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void pcm_ring_deinit(pcm_ring_t *r)
{
    if (r == NULL) {
        return;
    }
    if (r->lock != NULL) {
        vSemaphoreDelete((SemaphoreHandle_t)r->lock);
        r->lock = NULL;
    }
    if (r->data_sem != NULL) {
        vSemaphoreDelete((SemaphoreHandle_t)r->data_sem);
        r->data_sem = NULL;
    }
    free(r->buf);
    r->buf = NULL;
    r->cap = 0U;
}

void pcm_ring_reset(pcm_ring_t *r)
{
    if (r == NULL || r->lock == NULL) {
        return;
    }
    xSemaphoreTake((SemaphoreHandle_t)r->lock, portMAX_DELAY);
    r->head = 0U;
    r->tail = 0U;
    r->eof = false;
    xSemaphoreGive((SemaphoreHandle_t)r->lock);
    /* 清空计数信号量 */
    while (xSemaphoreTake((SemaphoreHandle_t)r->data_sem, 0) == pdTRUE) {
    }
}

size_t pcm_ring_used(pcm_ring_t *r)
{
    if (r == NULL || r->lock == NULL) {
        return 0U;
    }
    xSemaphoreTake((SemaphoreHandle_t)r->lock, portMAX_DELAY);
    size_t used = (r->head >= r->tail) ? (r->head - r->tail) : (r->cap - r->tail + r->head);
    xSemaphoreGive((SemaphoreHandle_t)r->lock);
    return used;
}

void pcm_ring_set_eof(pcm_ring_t *r, bool eof)
{
    if (r != NULL) {
        r->eof = eof;
    }
}

bool pcm_ring_is_eof(pcm_ring_t *r)
{
    return (r != NULL) ? r->eof : true;
}

size_t pcm_ring_write(pcm_ring_t *r, const void *data, size_t len,
                      volatile bool *stop, TickType_t timeout)
{
    if (r == NULL || r->lock == NULL || data == NULL || len == 0U) {
        return 0U;
    }
    const uint8_t *src = (const uint8_t *)data;
    size_t written = 0U;

    while (written < len) {
        if (stop != NULL && *stop) {
            break;
        }
        xSemaphoreTake((SemaphoreHandle_t)r->lock, portMAX_DELAY);
        size_t used = (r->head >= r->tail) ? (r->head - r->tail) : (r->cap - r->tail + r->head);
        size_t free_bytes = r->cap - used - 1U;
        size_t chunk = len - written;
        if (chunk > free_bytes) {
            chunk = free_bytes;
        }
        if (chunk > 0U) {
            size_t first = r->cap - r->head;
            if (first > chunk) {
                first = chunk;
            }
            memcpy(r->buf + r->head, src + written, first);
            if (chunk > first) {
                memcpy(r->buf, src + written + first, chunk - first);
            }
            r->head = (r->head + chunk) % r->cap;
            written += chunk;
        }
        xSemaphoreGive((SemaphoreHandle_t)r->lock);

        if (chunk > 0U) {
            xSemaphoreGive((SemaphoreHandle_t)r->data_sem);
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
    return written;
}

size_t pcm_ring_read(pcm_ring_t *r, void *out, size_t len, TickType_t timeout)
{
    if (r == NULL || r->lock == NULL || out == NULL || len == 0U) {
        return 0U;
    }
    if (xSemaphoreTake((SemaphoreHandle_t)r->data_sem, timeout) != pdTRUE) {
        return 0U;
    }

    size_t got = 0U;
    xSemaphoreTake((SemaphoreHandle_t)r->lock, portMAX_DELAY);
    size_t used = (r->head >= r->tail) ? (r->head - r->tail) : (r->cap - r->tail + r->head);
    size_t chunk = (len < used) ? len : used;
    if (chunk > 0U) {
        size_t first = r->cap - r->tail;
        if (first > chunk) {
            first = chunk;
        }
        memcpy(out, r->buf + r->tail, first);
        if (chunk > first) {
            memcpy((uint8_t *)out + first, r->buf, chunk - first);
        }
        r->tail = (r->tail + chunk) % r->cap;
        got = chunk;
    }
    xSemaphoreGive((SemaphoreHandle_t)r->lock);

    /* 还有剩余数据则重新置位信号，避免消费者漏唤醒 */
    if (got > 0U) {
        size_t left = (r->head >= r->tail) ? (r->head - r->tail)
                                           : (r->cap - r->tail + r->head);
        if (left > 0U) {
            xSemaphoreGive((SemaphoreHandle_t)r->data_sem);
        }
    }
    return got;
}
