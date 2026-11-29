#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "power_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化系统级设置覆盖层面板（默认隐藏，可从主界面与各应用顶部栏打开）
 */
void ui_settings_init(lv_obj_t *parent);

/**
 * @brief 打开设置面板并同步当前电源/设置状态
 */
void ui_settings_open(void);

/**
 * @brief 关闭设置面板
 */
void ui_settings_close(void);

/**
 * @brief 查询设置面板当前是否打开
 */
bool ui_settings_is_open(void);

/**
 * @brief 刷新设置面板中的电池与续航实时读数
 */
void ui_settings_refresh(const power_snapshot_t *snap);

#ifdef __cplusplus
}
#endif
