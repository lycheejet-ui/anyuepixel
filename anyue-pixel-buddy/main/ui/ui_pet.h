#pragma once

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建数字宠物主视图（占满顶栏与底部导航栏之间区域）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_pet_init(lv_obj_t *parent);

/**
 * @brief 显示/隐藏数字宠物视图并按需启停渲染与 IMU 定时器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_pet_set_active(bool active);

#ifdef __cplusplus
}
#endif
