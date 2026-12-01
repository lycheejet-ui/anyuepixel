#include <assert.h>
#include <stdio.h>

#include "ui_gesture_logic.h"

static void test_tap_within_deadzone(void)
{
    ui_gesture_tracker_t t;
    ui_gesture_tracker_init(&t);

    ui_gesture_tracker_press(&t, 240, 240, false);
    ui_gesture_tracker_move(&t, 246, 248);
    assert(ui_gesture_tracker_release(&t, 248, 250) == UI_GESTURE_TAP);
}

static void test_horizontal_swipes_and_threshold(void)
{
    ui_gesture_tracker_t t;
    ui_gesture_tracker_init(&t);

    /* 左滑超过 50px 且横向主导 */
    ui_gesture_tracker_press(&t, 340, 240, false);
    ui_gesture_tracker_move(&t, 300, 244);
    assert(ui_gesture_tracker_release(&t, 270, 248) == UI_GESTURE_SWIPE_LEFT);

    /* 右滑超过 50px 且横向主导 */
    ui_gesture_tracker_press(&t, 120, 240, false);
    ui_gesture_tracker_move(&t, 160, 242);
    assert(ui_gesture_tracker_release(&t, 195, 246) == UI_GESTURE_SWIPE_RIGHT);

    /* 超出死区(>=15px)但不足滑动阈值(50px)，既非 TAP 也非 SWIPE */
    ui_gesture_tracker_press(&t, 200, 200, false);
    ui_gesture_tracker_move(&t, 230, 202);
    assert(ui_gesture_tracker_release(&t, 240, 204) == UI_GESTURE_NONE);
}

static void test_vertical_swipes_and_axis_lock(void)
{
    ui_gesture_tracker_t t;
    ui_gesture_tracker_init(&t);

    /* 上滑 >= 60px */
    ui_gesture_tracker_press(&t, 240, 410, false);
    ui_gesture_tracker_move(&t, 242, 370);
    assert(ui_gesture_tracker_release(&t, 245, 330) == UI_GESTURE_SWIPE_UP);

    /* 下滑 >= 60px */
    ui_gesture_tracker_press(&t, 240, 100, false);
    ui_gesture_tracker_move(&t, 243, 145);
    assert(ui_gesture_tracker_release(&t, 244, 185) == UI_GESTURE_SWIPE_DOWN);

    /* 45 度斜滑必须因未满足 1.5x 方向锁而被拒绝，防误触 */
    ui_gesture_tracker_press(&t, 100, 100, false);
    ui_gesture_tracker_move(&t, 130, 128);
    assert(ui_gesture_tracker_release(&t, 175, 170) == UI_GESTURE_NONE);
}

static void test_gesture_lock_and_linear_pagination(void)
{
    ui_gesture_tracker_t t;
    ui_gesture_tracker_init(&t);

    /* 子控件锁定期间不输出任何切页手势 */
    ui_gesture_tracker_press(&t, 360, 240, true);
    ui_gesture_tracker_move(&t, 280, 240);
    assert(ui_gesture_tracker_release(&t, 200, 240) == UI_GESTURE_NONE);

    /* 线性不循环分页边界校验（4 页：0..3） */
    assert(ui_nav_step_index(0, 4, UI_GESTURE_SWIPE_RIGHT) == 0);
    assert(ui_nav_step_index(0, 4, UI_GESTURE_SWIPE_LEFT) == 1);
    assert(ui_nav_step_index(1, 4, UI_GESTURE_SWIPE_LEFT) == 2);
    assert(ui_nav_step_index(3, 4, UI_GESTURE_SWIPE_LEFT) == 3);
    assert(ui_nav_step_index(3, 4, UI_GESTURE_SWIPE_RIGHT) == 2);
    assert(ui_nav_step_index(2, 4, UI_GESTURE_TAP) == 2);
}

int main(void)
{
    test_tap_within_deadzone();
    test_horizontal_swipes_and_threshold();
    test_vertical_swipes_and_axis_lock();
    test_gesture_lock_and_linear_pagination();
    printf("test_ui_gesture_and_nav: ALL PASSED\n");
    return 0;
}
