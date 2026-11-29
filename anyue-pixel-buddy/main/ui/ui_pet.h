#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建数字宠物主视图（占满顶栏以下区域）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_pet_init(lv_obj_t *parent);

#ifdef __cplusplus
}
#endif
