#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 关机动画结束回调类型
 */
typedef void (*ui_splash_done_cb_t)(void *user_data);

/**
 * @brief 播放开机画面（公司 Logo 白色品牌卡片动态浮现，停留后淡出进入主界面）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_splash_play_boot(void);

/**
 * @brief 播放关机画面（公司 Logo 白色品牌卡片显现后慢慢隐去至纯黑）
 *
 * @note 需在持有 board_display_lock() 时调用
 * @param done_cb   动画完成回调（可为 NULL）
 * @param user_data 透传给回调的用户参数
 */
void ui_splash_play_shutdown(ui_splash_done_cb_t done_cb, void *user_data);

/**
 * @brief 当前是否正在播放开/关机画面
 */
bool ui_splash_is_active(void);

#ifdef __cplusplus
}
#endif
