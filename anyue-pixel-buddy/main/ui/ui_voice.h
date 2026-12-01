#pragma once

/*
 * 笑虾虾（Xiao Xia Xia）语音助手全屏页面（Page 3，480×480）
 *
 * - Voice-First 设计：复用笑虾虾表情作为视觉化身，展示状态、交互反馈与 2–3 行结构化短摘要，
 *   严禁实时转录字幕、聊天气泡、历史记录或技术错误码。
 * - 支持按住说话（Push-to-Talk，按下锁定全局滑屏）与播报中按住打断（Barge-in），
 *   并支持白名单动作确认弹窗与 TTS 失败兜底文字保留。
 */

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建笑虾虾语音助手全屏视图
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_voice_init(lv_obj_t *parent);

/**
 * @brief 启停视图定时器；失活时强制结束未完成按住手势并释放手势锁
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_voice_set_active(bool active);

#ifdef __cplusplus
}
#endif
