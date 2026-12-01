#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_PAGE_MASCOT = 0,
    UI_PAGE_WEATHER_CALENDAR,
    UI_PAGE_MARKET,
    UI_PAGE_VOICE,
    UI_PAGE_COUNT
} ui_page_id_t;

/**
 * @brief 主模块全屏页面统一生命周期与交互接口
 *
 * 所有回调均在持有 LVGL 锁（board_display_lock）的上下文中被 System Shell 调用。
 * 服务生命周期与页面生命周期分离：leave/suspend 只暂停页面动画与前端刷新定时器，
 * 不得销毁底层后台服务。
 */
typedef struct {
    ui_page_id_t id;
    const char *name;
    void (*create)(lv_obj_t *container);
    void (*enter)(void);
    void (*suspend)(void);
    void (*resume)(void);
    void (*leave)(void);
    void (*destroy)(void);
    bool (*on_tap)(int32_t x, int32_t y);
} ui_page_ops_t;

#ifdef __cplusplus
}
#endif
