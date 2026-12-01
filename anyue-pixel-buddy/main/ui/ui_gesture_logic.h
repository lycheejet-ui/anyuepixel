#pragma once

/*
 * 全局手势识别与线性分页纯 C 判定逻辑
 *
 * 与 LVGL / FreeRTOS 完全解耦，直接纳入 tests/host/ 纯 C 单元测试。
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_GESTURE_DEADZONE_PX  15
#define UI_GESTURE_SWIPE_H_PX   50
#define UI_GESTURE_SWIPE_V_PX   60

typedef enum {
    UI_GESTURE_NONE = 0,
    UI_GESTURE_TAP,
    UI_GESTURE_SWIPE_LEFT,
    UI_GESTURE_SWIPE_RIGHT,
    UI_GESTURE_SWIPE_UP,
    UI_GESTURE_SWIPE_DOWN,
} ui_gesture_type_t;

typedef enum {
    UI_GESTURE_AXIS_NONE = 0,
    UI_GESTURE_AXIS_HORIZ,
    UI_GESTURE_AXIS_VERT,
} ui_gesture_axis_t;

typedef struct {
    bool active;
    bool locked_at_press;
    int32_t start_x;
    int32_t start_y;
    int32_t max_abs_dx;
    int32_t max_abs_dy;
    ui_gesture_axis_t axis;
} ui_gesture_tracker_t;

/**
 * @brief 初始化手势追踪状态
 */
void ui_gesture_tracker_init(ui_gesture_tracker_t *t);

/**
 * @brief 记录按下坐标与锁定状态（若已锁定则整个手势周期忽略滑动/点击派发）
 */
void ui_gesture_tracker_press(ui_gesture_tracker_t *t, int32_t x, int32_t y, bool locked);

/**
 * @brief 更新移动坐标并在越过死区后进行 1.5x 方向锁定
 */
void ui_gesture_tracker_move(ui_gesture_tracker_t *t, int32_t x, int32_t y);

/**
 * @brief 释放时输出最终识别结果（TAP / SWIPE_* / NONE），并重置追踪状态
 */
ui_gesture_type_t ui_gesture_tracker_release(ui_gesture_tracker_t *t, int32_t x, int32_t y);

/**
 * @brief 计算线性非循环分页的下一步页面索引（首尾不回绕，每次最多切换一页）
 */
int ui_nav_step_index(int current, int count, ui_gesture_type_t gesture);

#ifdef __cplusplus
}
#endif
