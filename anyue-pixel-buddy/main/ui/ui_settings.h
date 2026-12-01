#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "power_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化独立系统设置覆盖层（默认位于屏幕下方隐藏，通过主屏上滑呼出）
 */
void ui_settings_init(lv_obj_t *parent);

/**
 * @brief 向上滑入打开设置覆盖层并同步当前电源/设置状态
 */
void ui_settings_open(void);

/**
 * @brief 向下滑出关闭设置覆盖层，并通知 Shell 恢复原活跃主模块
 */
void ui_settings_close(void);

/**
 * @brief 查询设置覆盖层当前是否处于打开状态
 */
bool ui_settings_is_open(void);

/**
 * @brief 查询设置子页面当前是否打开（打开时锁定全局下滑手势）
 */
bool ui_settings_has_subpage_open(void);

/**
 * @brief 查询设置列表是否位于顶部（仅顶部允许下滑手势关闭，避免与滚动冲突）
 */
bool ui_settings_is_at_top(void);

/**
 * @brief 刷新设置面板中的电池、续航与 Wi-Fi 实时读数
 */
void ui_settings_refresh(const power_snapshot_t *snap);

#ifdef __cplusplus
}
#endif
