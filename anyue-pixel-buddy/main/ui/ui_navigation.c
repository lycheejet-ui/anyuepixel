#include "ui_navigation.h"

#include <stddef.h>
#include "esp_log.h"
#include "ui_theme.h"

static const char *TAG = "ui_nav";

#define NAV_SCREEN_W        480
#define NAV_SCREEN_H        480
#define NAV_SLIDE_MS        200U

static lv_obj_t *s_viewport = NULL;
static lv_obj_t *s_stage = NULL;
static lv_obj_t *s_containers[UI_PAGE_COUNT];
static lv_obj_t *s_dots[UI_PAGE_COUNT];
static const ui_page_ops_t *s_pages[UI_PAGE_COUNT];

static ui_page_id_t s_active = UI_PAGE_MASCOT;
static bool s_has_entered = false;
static uint8_t s_suspend_depth = 0;

static void anim_set_stage_x(void *var, int32_t v)
{
    lv_obj_set_x((lv_obj_t *)var, v);
}

static void sync_dots(ui_page_id_t active)
{
    for (int i = 0; i < (int)UI_PAGE_COUNT; i++) {
        if (s_dots[i] == NULL) {
            continue;
        }
        bool is_cur = (i == (int)active);
        lv_obj_set_width(s_dots[i], is_cur ? 24 : 8);
        lv_obj_set_style_bg_color(
            s_dots[i],
            lv_color_hex(is_cur ? UI_THEME_COLOR_BRAND_RED : 0xFFFFFF),
            LV_PART_MAIN);
        lv_obj_set_style_bg_opa(
            s_dots[i],
            is_cur ? LV_OPA_COVER : LV_OPA_30,
            LV_PART_MAIN);
    }
}

void ui_navigation_init(lv_obj_t *parent)
{
    if (s_viewport != NULL || parent == NULL) {
        return;
    }

    s_viewport = lv_obj_create(parent);
    lv_obj_set_scrollable(s_viewport, false);
    lv_obj_set_size(s_viewport, NAV_SCREEN_W, NAV_SCREEN_H);
    lv_obj_set_pos(s_viewport, 0, 0);
    lv_obj_set_style_bg_color(s_viewport, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_viewport, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_viewport, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_viewport, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_viewport, 0, LV_PART_MAIN);

    s_stage = lv_obj_create(s_viewport);
    lv_obj_set_scrollable(s_stage, false);
    lv_obj_set_size(s_stage, NAV_SCREEN_W * (int32_t)UI_PAGE_COUNT, NAV_SCREEN_H);
    lv_obj_set_pos(s_stage, 0, 0);
    lv_obj_set_style_bg_opa(s_stage, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_stage, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_stage, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_stage, 0, LV_PART_MAIN);

    for (int i = 0; i < (int)UI_PAGE_COUNT; i++) {
        lv_obj_t *slot = lv_obj_create(s_stage);
        lv_obj_set_scrollable(slot, false);
        lv_obj_set_size(slot, NAV_SCREEN_W, NAV_SCREEN_H);
        lv_obj_set_pos(slot, i * NAV_SCREEN_W, 0);
        lv_obj_set_style_bg_color(slot, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(slot, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(slot, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(slot, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(slot, 0, LV_PART_MAIN);
        s_containers[i] = slot;
        s_pages[i] = NULL;
    }

    /* 底部被动 4 点指示条（非 Tab Bar，不响应点击） */
    lv_obj_t *dot_row = lv_obj_create(s_viewport);
    lv_obj_remove_style_all(dot_row);
    lv_obj_set_size(dot_row, 140, 12);
    lv_obj_align(dot_row, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_obj_set_flex_flow(dot_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dot_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dot_row, 10, LV_PART_MAIN);
    lv_obj_set_clickable(dot_row, false);

    for (int i = 0; i < (int)UI_PAGE_COUNT; i++) {
        lv_obj_t *d = lv_obj_create(dot_row);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 8, 8);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(d, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(d, LV_OPA_30, LV_PART_MAIN);
        lv_obj_set_clickable(d, false);
        s_dots[i] = d;
    }

    /* 最底端上滑设置微提示条 */
    lv_obj_t *cue = lv_obj_create(s_viewport);
    lv_obj_remove_style_all(cue);
    lv_obj_set_size(cue, 42, 4);
    lv_obj_align(cue, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_obj_set_style_radius(cue, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(cue, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(cue, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_clickable(cue, false);

    sync_dots(UI_PAGE_MASCOT);
}

void ui_navigation_register_page(const ui_page_ops_t *ops)
{
    if (ops == NULL || ops->id >= UI_PAGE_COUNT || s_containers[ops->id] == NULL) {
        return;
    }
    s_pages[ops->id] = ops;
    if (ops->create != NULL) {
        ops->create(s_containers[ops->id]);
    }
    ESP_LOGI(TAG, "注册页面[%d]: %s", (int)ops->id, ops->name != NULL ? ops->name : "unnamed");
}

void ui_navigation_go_to(ui_page_id_t target, bool animate)
{
    if (s_stage == NULL || target >= UI_PAGE_COUNT) {
        return;
    }

    if (s_has_entered && target == s_active) {
        return;
    }

    if (s_has_entered && s_pages[s_active] != NULL && s_pages[s_active]->leave != NULL) {
        s_pages[s_active]->leave();
    }

    s_active = target;
    s_has_entered = true;
    int32_t dest_x = -(int32_t)target * NAV_SCREEN_W;

    lv_anim_delete(s_stage, anim_set_stage_x);
    if (animate) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_stage);
        lv_anim_set_exec_cb(&a, anim_set_stage_x);
        lv_anim_set_values(&a, lv_obj_get_x(s_stage), dest_x);
        lv_anim_set_duration(&a, NAV_SLIDE_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    } else {
        lv_obj_set_x(s_stage, dest_x);
    }

    if (s_suspend_depth == 0U && s_pages[s_active] != NULL && s_pages[s_active]->enter != NULL) {
        s_pages[s_active]->enter();
    }

    sync_dots(s_active);
    ESP_LOGI(TAG, "切换至主模块[%d]: %s",
             (int)s_active,
             (s_pages[s_active] != NULL && s_pages[s_active]->name != NULL) ? s_pages[s_active]->name : "unknown");
}

bool ui_navigation_handle_swipe(ui_gesture_type_t gesture)
{
    int next = ui_nav_step_index((int)s_active, (int)UI_PAGE_COUNT, gesture);
    if (next == (int)s_active) {
        return false;
    }
    ui_navigation_go_to((ui_page_id_t)next, true);
    return true;
}

void ui_navigation_dispatch_tap(int32_t x, int32_t y)
{
    if (!s_has_entered || s_suspend_depth > 0U || s_active >= UI_PAGE_COUNT) {
        return;
    }
    const ui_page_ops_t *ops = s_pages[s_active];
    if (ops != NULL && ops->on_tap != NULL) {
        (void)ops->on_tap(x, y);
    }
}

void ui_navigation_suspend_active(void)
{
    if (s_suspend_depth == 0U && s_has_entered && s_active < UI_PAGE_COUNT) {
        const ui_page_ops_t *ops = s_pages[s_active];
        if (ops != NULL && ops->suspend != NULL) {
            ops->suspend();
        }
    }
    if (s_suspend_depth < UINT8_MAX) {
        s_suspend_depth++;
    }
}

void ui_navigation_resume_active(void)
{
    if (s_suspend_depth == 0U) {
        return;
    }
    s_suspend_depth--;
    if (s_suspend_depth == 0U && s_has_entered && s_active < UI_PAGE_COUNT) {
        const ui_page_ops_t *ops = s_pages[s_active];
        if (ops != NULL && ops->resume != NULL) {
            ops->resume();
        }
    }
}

lv_obj_t *ui_navigation_get_container(ui_page_id_t id)
{
    if (id >= UI_PAGE_COUNT) {
        return NULL;
    }
    return s_containers[id];
}

ui_page_id_t ui_navigation_active_page(void)
{
    return s_active;
}
