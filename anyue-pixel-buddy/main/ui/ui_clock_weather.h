#pragma once

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建时钟与天气视图（480×380 内容区，默认隐藏且暂停定时器）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_clock_weather_init(lv_obj_t *parent);

/**
 * @brief 激活或隐藏时钟与天气视图，并按需启停刷新定时器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_clock_weather_set_active(bool active);

#ifdef __cplusplus
}
#endif
