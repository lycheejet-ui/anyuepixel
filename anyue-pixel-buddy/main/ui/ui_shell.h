#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_APP_PET = 0,
    UI_APP_CLOCK_WEATHER,
    UI_APP_MARKET,
    UI_APP_VOICE,
    UI_APP_COUNT
} ui_app_id_t;

/**
 * @brief 初始化四应用轻量 UI Shell（加载主应用视图并创建底部 4 应用导航栏）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_shell_init(lv_obj_t *parent);

/**
 * @brief 切换当前活跃应用（自动暂停切出页定时器并恢复切入页定时器）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_shell_switch_app(ui_app_id_t app);

/**
 * @brief 获取当前活跃应用 ID
 */
ui_app_id_t ui_shell_active_app(void);

#ifdef __cplusplus
}
#endif
