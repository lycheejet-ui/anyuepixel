#include "ui_gesture.h"

#include <stddef.h>
#include "esp_log.h"
#include "power_manager.h"
#include "ui_hw_baseline.h"
#include "ui_settings.h"
#include "ui_weather_calendar.h"
#include "ui_wifi.h"

static const char *TAG = "ui_gesture";

#define GESTURE_POLL_MS     20U

static lv_indev_t *s_indev = NULL;
static lv_timer_t *s_poll_timer = NULL;
static ui_gesture_cb_t s_cb = NULL;
static ui_gesture_tracker_t s_tracker;
static bool s_locked = false;

static lv_indev_t *find_pointer_indev(void)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev != NULL) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            return indev;
        }
        indev = lv_indev_get_next(indev);
    }
    return NULL;
}

static bool modal_blocks_global_gesture(void)
{
    return ui_wifi_is_open() ||
           ui_hw_baseline_is_diagnostics_open() ||
           ui_settings_has_subpage_open() ||
           ui_weather_calendar_is_overlay_open();
}

static void poll_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_indev == NULL || !s_tracker.active) {
        return;
    }
    lv_point_t pt = {0};
    lv_indev_get_point(s_indev, &pt);
    ui_gesture_tracker_move(&s_tracker, pt.x, pt.y);
}

static void on_indev_event(lv_event_t *e)
{
    lv_indev_t *indev = (lv_indev_t *)lv_event_get_user_data(e);
    if (indev == NULL) {
        return;
    }

    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        power_manager_notify_activity();
        if (modal_blocks_global_gesture()) {
            ui_gesture_tracker_init(&s_tracker);
            return;
        }
        lv_point_t pt = {0};
        lv_indev_get_point(indev, &pt);
        ui_gesture_tracker_press(&s_tracker, pt.x, pt.y, s_locked);
        if (s_poll_timer != NULL) {
            lv_timer_resume(s_poll_timer);
        }
    } else if (code == LV_EVENT_INDEV_RESET) {
        ui_gesture_tracker_init(&s_tracker);
        if (s_poll_timer != NULL) {
            lv_timer_pause(s_poll_timer);
        }
    } else if (code == LV_EVENT_RELEASED) {
        if (s_poll_timer != NULL) {
            lv_timer_pause(s_poll_timer);
        }
        if (!s_tracker.active) {
            return;
        }
        lv_point_t pt = {0};
        lv_indev_get_point(indev, &pt);
        ui_gesture_type_t g = ui_gesture_tracker_release(&s_tracker, pt.x, pt.y);
        if (g != UI_GESTURE_NONE && s_cb != NULL && !modal_blocks_global_gesture()) {
            s_cb(g, pt.x, pt.y);
        }
    }
}

void ui_gesture_init(ui_gesture_cb_t cb)
{
    s_cb = cb;
    ui_gesture_tracker_init(&s_tracker);

    if (s_indev == NULL) {
        s_indev = find_pointer_indev();
        if (s_indev == NULL) {
            ESP_LOGW(TAG, "未找到触摸指针设备，全局手势未启用");
            return;
        }
        lv_indev_add_event_cb(s_indev, on_indev_event, LV_EVENT_ALL, s_indev);
    }

    if (s_poll_timer == NULL) {
        s_poll_timer = lv_timer_create(poll_timer_cb, GESTURE_POLL_MS, NULL);
        if (s_poll_timer != NULL) {
            lv_timer_pause(s_poll_timer);
        }
    }

    ESP_LOGI(TAG, "全局方向锁定手势仲裁已就绪 (H>=%dpx, V>=%dpx, deadzone=%dpx)",
             UI_GESTURE_SWIPE_H_PX, UI_GESTURE_SWIPE_V_PX, UI_GESTURE_DEADZONE_PX);
}

void ui_gesture_set_locked(bool locked)
{
    s_locked = locked;
    if (locked && s_tracker.active) {
        s_tracker.locked_at_press = true;
    }
}

bool ui_gesture_is_locked(void)
{
    return s_locked;
}
