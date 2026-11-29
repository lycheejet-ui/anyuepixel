#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 关机动画播放完成回调
 *
 * @note 回调在 LVGL 任务上下文执行，不得在其中执行长时间阻塞操作或再次获取显示锁。
 */
typedef void (*ui_splash_done_cb_t)(void *user_data);

/**
 * @brief 播放开机品牌动画（约 4.0 s）
 *
 * 深色舞台渐入 → 品牌红弧自左向右绘制 → 「悦」「先」「行」依次上浮渐显
 * → 高光掠过 → 整体淡出，露出主界面。
 *
 * @note 需在持有 board_display_lock() 时调用。
 */
void ui_splash_play_boot(void);

/**
 * @brief 播放关机品牌动画（约 3.6 s）
 *
 * 完整 Logo 显现 → 高光减弱 → 「行」「先」「悦」依次下沉隐去
 * → 红弧自右向左收缩 → 背景渐暗至纯黑。
 *
 * @note 需在持有 board_display_lock() 时调用。
 * @param done_cb   动画完成回调（可为 NULL），用于通知电源管理任务执行断电
 * @param user_data 透传给回调的用户参数
 */
void ui_splash_play_shutdown(ui_splash_done_cb_t done_cb, void *user_data);

/**
 * @brief 关机动画正常结束后的收尾：释放舞台与品牌对象，仅保留纯黑底板
 *
 * 保留纯黑底板是为了避免断电前主界面重新闪出。
 *
 * @note 需在持有 board_display_lock() 时调用。
 */
void ui_splash_shutdown_settle(void);

/**
 * @brief 关机失败时彻底清理：删除包括纯黑底板在内的全部对象，恢复底层界面
 *
 * 可重复调用，内部保证幂等。
 *
 * @note 需在持有 board_display_lock() 时调用。
 */
void ui_splash_abort(void);

#ifdef __cplusplus
}
#endif
