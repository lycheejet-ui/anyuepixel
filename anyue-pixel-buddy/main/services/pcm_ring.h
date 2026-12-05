#pragma once

/*
 * 单生产者/单消费者 PCM 环形缓冲（PSRAM）
 *
 * 生产者：TTS 下载/重采样任务；消费者：音频播放任务。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t head;
    size_t tail;
    void *lock;
    void *data_sem;
    volatile bool eof;
} pcm_ring_t;

esp_err_t pcm_ring_init(pcm_ring_t *r, size_t cap);
void pcm_ring_deinit(pcm_ring_t *r);
void pcm_ring_reset(pcm_ring_t *r);
void pcm_ring_set_eof(pcm_ring_t *r, bool eof);
bool pcm_ring_is_eof(pcm_ring_t *r);
size_t pcm_ring_used(pcm_ring_t *r);

/** 写入全部数据（满时阻塞等待，stop 置位则返回 0） */
size_t pcm_ring_write(pcm_ring_t *r, const void *data, size_t len,
                      volatile bool *stop, TickType_t timeout);

/** 读取最多 len 字节（无数据时等待；EOF 且空返回 0） */
size_t pcm_ring_read(pcm_ring_t *r, void *out, size_t len, TickType_t timeout);

#ifdef __cplusplus
}
#endif
