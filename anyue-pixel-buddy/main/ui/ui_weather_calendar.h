#pragma once

/*
 * Weather & Calendar 双模式全屏页面（Page 1，480×480）
 *
 * - Weather（开机默认）：4 层精简左对齐天气卡片 + 7 态动态渐变配色 + 离线/缓存状态胶囊。
 * - Calendar（同屏单击切换）：深墨青 + 香槟金配色 + 1900-2100 离线农历 + 权威黄历宜忌 + 零点自动翻日。
 * - 不增加任何 Tab 或切换按钮；切换页面并返回时保留当前会话停留模式。
 */

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建 Weather & Calendar 双模式全屏视图
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_weather_calendar_init(lv_obj_t *parent);

/**
 * @brief 启停后台轮询刷新定时器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_weather_calendar_set_active(bool active);

/**
 * @brief 处理全局手势仲裁派发的单击事件（Weather ↔ Calendar 切换）
 */
void ui_weather_calendar_on_tap(void);

#ifdef __cplusplus
}
#endif
