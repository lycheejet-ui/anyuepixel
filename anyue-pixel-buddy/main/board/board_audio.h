#pragma once

#include <stdbool.h>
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

#ifdef __cplusplus
}
#endif
