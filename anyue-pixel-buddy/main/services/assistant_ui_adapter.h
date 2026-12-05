#pragma once

/*
 * 助手页面 UI 适配层
 *
 * - CONFIG_ANYUE_CHAT_V1=y：把 chat_service 快照映射为既有 voice_snapshot_t，
 *   复用笑虾虾头像/状态机/页面生命周期，V1 不启用麦克风。
 * - 关闭时：保持原有 voice_service（录音 + 后端）行为不变，供 V2/V3 使用。
 */

#include <stdbool.h>

#include "voice_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 当前是否为文字对话模式（V1） */
bool assistant_ui_is_text_mode(void);

/** @brief 读取当前页面快照（线程安全，UI 任务调用） */
void assistant_ui_get_snapshot(voice_snapshot_t *out);

/** @brief 页面进入（V1：不启动任何请求） */
void assistant_ui_on_enter(void);

/** @brief 页面离开（V1：取消在途请求） */
void assistant_ui_on_leave(void);

/** @brief 页面轮询（V1：空实现，仅保留调用点） */
void assistant_ui_tick(void);

/** @brief 按下麦克风（V2：开始录音 / 打断播报；V1 文字模式忽略） */
void assistant_ui_ptt_press(void);

/** @brief 松开麦克风（V2：结束录音并提交） */
void assistant_ui_ptt_release(void);

/** @brief 手势丢失（V2：取消当前录音） */
void assistant_ui_ptt_cancel(void);

#ifdef __cplusplus
}
#endif
