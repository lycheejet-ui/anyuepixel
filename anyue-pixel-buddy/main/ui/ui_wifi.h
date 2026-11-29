#pragma once

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建 Wi-Fi 配置面板（默认隐藏）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_wifi_init(lv_obj_t *parent);

/**
 * @brief 打开面板并触发一次扫描
 */
void ui_wifi_open(void);

/**
 * @brief 关闭面板
 */
void ui_wifi_close(void);

/**
 * @brief 面板当前是否可见
 */
bool ui_wifi_is_open(void);

#ifdef __cplusplus
}
#endif
