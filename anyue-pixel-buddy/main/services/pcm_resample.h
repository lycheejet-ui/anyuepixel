#pragma once

/*
 * 24 kHz → 16 kHz 单声道 16-bit PCM 流式重采样（纯 C，可主机测试）
 *
 * DeepSeek TTS 输出 24 kHz PCM，而板载 ES8311 播放链路固定 16 kHz，
 * 因此在下载过程中按 3:2 比例做线性插值降采样，避免整段二次搬运。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double phase;     /*!< 当前块内的输入位置（以输入样本为单位） */
    int16_t last;     /*!< 上一块最后一个样本，用于跨块插值 */
    bool primed;
} pcm_rs_t;

void pcm_rs_init(pcm_rs_t *st);

/**
 * @brief 将 24 kHz 输入块转换为 16 kHz 输出块（可跨块连续调用）
 *
 * @param in        输入样本
 * @param in_count  输入样本数
 * @param out       输出缓冲（容量需 >= in_count * 2 / 3 + 2）
 * @param out_cap   输出容量（样本数）
 * @return 实际输出样本数
 */
size_t pcm_rs_24k_to_16k(pcm_rs_t *st, const int16_t *in, size_t in_count,
                         int16_t *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
