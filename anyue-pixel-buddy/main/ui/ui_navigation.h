#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "ui_gesture_logic.h"
#include "ui_page.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化四页线性横向轮播导航器与 4 点被动页码指示器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_navigation_init(lv_obj_t *parent);

/**
 * @brief 注册主模块页面实现并挂载到对应 480×480 容器
 */
void ui_navigation_register_page(const ui_page_ops_t *ops);

/**
 * @brief 线性切换至目标主页面（自动执行 leave / 200ms 滑动 / enter）
 */
void ui_navigation_go_to(ui_page_id_t target, bool animate);

/**
 * @brief 处理水平左右滑手势（每次最多切换一页，首尾不循环）
 */
bool ui_navigation_handle_swipe(ui_gesture_type_t gesture);

/**
 * @brief 将未达到滑动阈值的单击转发给当前活跃页面
 */
void ui_navigation_dispatch_tap(int32_t x, int32_t y);

/**
 * @brief 暂停或恢复当前活跃页面定时器与交互（供 Settings 遮罩与 DISPLAY_OFF 共用）
 */
void ui_navigation_suspend_active(void);
void ui_navigation_resume_active(void);

/**
 * @brief 获取当前页面容器对象或当前活跃页索引
 */
lv_obj_t *ui_navigation_get_container(ui_page_id_t id);
ui_page_id_t ui_navigation_active_page(void);

#ifdef __cplusplus
}
#endif
