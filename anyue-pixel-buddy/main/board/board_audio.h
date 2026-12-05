#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化板载音频（ES8311 扬声器 + ES7210 双麦 + GPIO46 功放使能）
 *
 * @param initial_volume 初始音量（0 ~ 100）
 * @param initial_mute   初始静音状态
 * @return esp_err_t ESP_OK 表示初始化成功
 */
esp_err_t board_audio_init(int initial_volume, bool initial_mute);

/**
 * @brief 检查音频子系统是否就绪
 */
bool board_audio_is_ready(void);

/**
 * @brief 设置主输出音量（0 ~ 100）
 */
esp_err_t board_audio_set_volume(int vol_0_100);

/**
 * @brief 设置扬声器输出静音状态（解除静音时自动恢复当前音量）
 */
esp_err_t board_audio_set_mute(bool mute);

/**
 * @brief 播放一段短提示音（约 120 ms 880 Hz 正弦波）用于硬件发声验收
 */
esp_err_t board_audio_play_test_tone(void);

/**
 * @brief 按需单次采集麦克风 RMS 幅度（约 32 ms），不保持常驻监听
 *
 * @param[out] out_rms 计算得到的整数 RMS 幅度
 * @return esp_err_t ESP_OK 表示采集成功
 */
esp_err_t board_audio_sample_mic_rms(uint16_t *out_rms);

/**
 * @brief 录制 16 kHz / 16-bit / 单声道 PCM（底层读取 ES7210 双声道后混音，支持按需停止与实时 RMS 输出）
 *
 * @param[out] out_mono_pcm 外部调用方提供的单声道样本缓冲
 * @param[in]  max_samples  缓冲可容纳的最大样本数
 * @param[out] out_samples  实际写入的单声道样本数
 * @param[in]  stop_flag    置 true 时在当前 32 ms 块结束后立即停止录制
 * @param[out] out_live_rms 可选实时 RMS 输出（每 32 ms 刷新）
 */
esp_err_t board_audio_record_pcm(int16_t *out_mono_pcm,
                                 size_t max_samples,
                                 size_t *out_samples,
                                 volatile bool *stop_flag,
                                 volatile uint16_t *out_live_rms);

/**
 * @brief 播放 16 kHz / 16-bit / 单声道 PCM（自动扩展至 ES8311 双声道，支持每 16 ms 响应打断信号）
 *
 * @param[in] mono_pcm     单声道 PCM 样本指针
 * @param[in] sample_count 样本总数
 * @param[in] stop_flag    置 true 时立即中断后续块并清空 DMA 尾端
 */
esp_err_t board_audio_play_pcm_mono(const int16_t *mono_pcm,
                                    size_t sample_count,
                                    volatile bool *stop_flag);

/**
 * @brief 流式播放：begin 获取音频所有权，write 可多次写入，end 释放。
 *
 * 与 record/play 互斥；write 在 stop_flag 置位时返回 ESP_ERR_INVALID_STATE。
 */
esp_err_t board_audio_play_stream_begin(void);
esp_err_t board_audio_play_stream_write(const int16_t *mono_pcm, size_t sample_count,
                                        volatile bool *stop_flag);
esp_err_t board_audio_play_stream_end(void);

#ifdef __cplusplus
}
#endif
