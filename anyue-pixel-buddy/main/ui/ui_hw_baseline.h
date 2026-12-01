#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建主界面：顶栏 + 数字宠物主视图 + 诊断面板 + 系统设置入口
 *
 * 诊断面板默认隐藏，可从设置面板进入；需在持有 board_display_lock 时调用。
 */
/**
 * @brief 创建全屏 UI 外壳与诊断覆盖层（不再绘制 48px 固定顶栏）
 *
 * 诊断面板默认隐藏，可从设置面板进入；需在持有 board_display_lock() 时调用。
 */
void ui_hw_baseline_create(void);

/**
 * @brief 查询硬件诊断面板当前是否打开
 */
bool ui_hw_baseline_is_diagnostics_open(void);

/**
 * @brief 显示硬件诊断面板（PMU / RTC / IMU / 音频基线读数）
 *
 * @note 需在持有 board_display_lock 时调用
 */
void ui_hw_baseline_show_diagnostics(void);

/**
 * @brief 隐藏硬件诊断面板
 *
 * @note 需在持有 board_display_lock 时调用
 */
void ui_hw_baseline_hide_diagnostics(void);

#ifdef __cplusplus
}
#endif
