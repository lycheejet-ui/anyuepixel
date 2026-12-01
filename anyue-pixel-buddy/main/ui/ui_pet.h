#pragma once

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建吉祥物主视图（Stage 1 占满 480×480 页面容器，Stage 2 迁移笑虾虾资产）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_pet_init(lv_obj_t *parent);

/**
 * @brief 启停视图渲染、状态更新与 IMU 摇晃定时器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_pet_set_active(bool active);

/**
 * @brief 处理全局手势仲裁派发的轻触互动
 */
void ui_pet_on_tap(void);

#ifdef __cplusplus
}
#endif
