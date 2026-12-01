#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "ui_gesture_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ui_gesture_cb_t)(ui_gesture_type_t gesture, int32_t x, int32_t y);

/**
 * @brief 初始化全局手势仲裁器，挂载至主指针输入设备
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_gesture_init(ui_gesture_cb_t cb);

/**
 * @brief 锁定/解锁全局滑动手势（供滑条拖动、代码键盘、PTT 按住说话等子控件独占使用）
 */
void ui_gesture_set_locked(bool locked);

/**
 * @brief 查询全局手势当前是否被子控件锁定
 */
bool ui_gesture_is_locked(void);

#ifdef __cplusplus
}
#endif
