#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "ui_page.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_APP_PET = UI_PAGE_MASCOT,
    UI_APP_CLOCK_WEATHER = UI_PAGE_WEATHER_CALENDAR,
    UI_APP_MARKET = UI_PAGE_MARKET,
    UI_APP_VOICE = UI_PAGE_VOICE,
    UI_APP_COUNT = UI_PAGE_COUNT
} ui_app_id_t;

/**
 * @brief 初始化全屏四模块系统 Shell（统一导航、方向锁手势仲裁与主题字体）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_shell_init(lv_obj_t *parent);

/**
 * @brief 切换当前活跃主模块（线性滑动至目标页并触发页面生命周期）
 */
void ui_shell_switch_app(ui_app_id_t app);

/**
 * @brief 获取当前活跃主模块 ID
 */
ui_app_id_t ui_shell_active_app(void);

/**
 * @brief Settings 覆盖层关闭后通知 Shell 恢复原活跃页面
 */
void ui_shell_on_settings_closed(void);

/**
 * @brief 同步电源管理器 DISPLAY_OFF 状态，集中暂停或恢复活跃页面定时任务
 */
void ui_shell_set_display_suspended(bool suspended);

#ifdef __cplusplus
}
#endif
