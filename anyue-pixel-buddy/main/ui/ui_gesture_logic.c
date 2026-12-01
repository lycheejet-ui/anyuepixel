#include "ui_gesture_logic.h"

#include <stddef.h>

static int32_t abs_i32(int32_t v)
{
    return (v < 0) ? -v : v;
}

void ui_gesture_tracker_init(ui_gesture_tracker_t *t)
{
    if (t == NULL) {
        return;
    }
    t->active = false;
    t->locked_at_press = false;
    t->start_x = 0;
    t->start_y = 0;
    t->max_abs_dx = 0;
    t->max_abs_dy = 0;
    t->axis = UI_GESTURE_AXIS_NONE;
}

void ui_gesture_tracker_press(ui_gesture_tracker_t *t, int32_t x, int32_t y, bool locked)
{
    if (t == NULL) {
        return;
    }
    t->active = true;
    t->locked_at_press = locked;
    t->start_x = x;
    t->start_y = y;
    t->max_abs_dx = 0;
    t->max_abs_dy = 0;
    t->axis = UI_GESTURE_AXIS_NONE;
}

void ui_gesture_tracker_move(ui_gesture_tracker_t *t, int32_t x, int32_t y)
{
    if (t == NULL || !t->active || t->locked_at_press) {
        return;
    }

    int32_t adx = abs_i32(x - t->start_x);
    int32_t ady = abs_i32(y - t->start_y);

    if (adx > t->max_abs_dx) {
        t->max_abs_dx = adx;
    }
    if (ady > t->max_abs_dy) {
        t->max_abs_dy = ady;
    }

    if (t->axis == UI_GESTURE_AXIS_NONE) {
        int32_t dom = (adx > ady) ? adx : ady;
        if (dom >= UI_GESTURE_DEADZONE_PX) {
            if ((adx * 2) >= (ady * 3)) {
                t->axis = UI_GESTURE_AXIS_HORIZ;
            } else if ((ady * 2) >= (adx * 3)) {
                t->axis = UI_GESTURE_AXIS_VERT;
            }
        }
    }
}

ui_gesture_type_t ui_gesture_tracker_release(ui_gesture_tracker_t *t, int32_t x, int32_t y)
{
    if (t == NULL || !t->active) {
        return UI_GESTURE_NONE;
    }

    ui_gesture_tracker_move(t, x, y);

    bool locked = t->locked_at_press;
    int32_t dx = x - t->start_x;
    int32_t dy = y - t->start_y;
    int32_t adx = abs_i32(dx);
    int32_t ady = abs_i32(dy);
    int32_t max_disp = (t->max_abs_dx > t->max_abs_dy) ? t->max_abs_dx : t->max_abs_dy;
    ui_gesture_axis_t axis = t->axis;

    t->active = false;
    t->locked_at_press = false;
    t->axis = UI_GESTURE_AXIS_NONE;

    if (locked) {
        return UI_GESTURE_NONE;
    }

    if (axis == UI_GESTURE_AXIS_HORIZ && adx >= UI_GESTURE_SWIPE_H_PX) {
        return (dx < 0) ? UI_GESTURE_SWIPE_LEFT : UI_GESTURE_SWIPE_RIGHT;
    }

    if (axis == UI_GESTURE_AXIS_VERT && ady >= UI_GESTURE_SWIPE_V_PX) {
        return (dy < 0) ? UI_GESTURE_SWIPE_UP : UI_GESTURE_SWIPE_DOWN;
    }

    if (axis == UI_GESTURE_AXIS_NONE && max_disp < UI_GESTURE_DEADZONE_PX) {
        return UI_GESTURE_TAP;
    }

    return UI_GESTURE_NONE;
}

int ui_nav_step_index(int current, int count, ui_gesture_type_t gesture)
{
    if (count <= 0) {
        return 0;
    }
    if (current < 0) {
        current = 0;
    } else if (current >= count) {
        current = count - 1;
    }

    if (gesture == UI_GESTURE_SWIPE_LEFT) {
        return (current + 1 < count) ? (current + 1) : (count - 1);
    }
    if (gesture == UI_GESTURE_SWIPE_RIGHT) {
        return (current > 0) ? (current - 1) : 0;
    }
    return current;
}
