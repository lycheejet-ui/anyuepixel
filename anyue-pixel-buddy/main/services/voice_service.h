#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "voice_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动笑虾虾语音助手后台任务（管理按住录音、裸 WAV 上传、TTS 播报与即时打断）
 */
esp_err_t voice_service_init(void);

/**
 * @brief 读取语音助手当前 UI 快照（线程安全，不阻塞 UI）
 */
void voice_service_get_snapshot(voice_snapshot_t *out);

/**
 * @brief 按住说话 / 播报中按住打断：立刻中断当前播报并开启新一轮录音
 */
void voice_service_start_listening(void);

/**
 * @brief 松开按键结束录音并异步提交至 /v1/assistant/turn
 */
void voice_service_stop_and_submit(void);

/**
 * @brief 取消当前录音或中止播报并回到 IDLE（切页/失活/手势丢失时调用）
 */
void voice_service_cancel(void);

/**
 * @brief 用户确认或取消待确认动作（白名单动作二次确认）
 */
void voice_service_confirm_pending_action(bool accept);

/**
 * @brief UI 定时器周期驱动，用于播报完成/错误态静默后自动归位 IDLE
 */
void voice_service_tick(void);

#ifdef __cplusplus
}
#endif
