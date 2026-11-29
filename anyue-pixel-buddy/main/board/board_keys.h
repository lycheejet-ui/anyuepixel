#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化板载用户按键 (GPIO18，低电平有效，内部上拉)
 *
 * @return esp_err_t ESP_OK 表示配置成功
 */
esp_err_t board_keys_init(void);

/**
 * @brief 轮询检测一次有效用户按键按下事件（带 50 ms 消抖）
 *
 * @return true 检测到一次新的按下事件
 */
bool board_keys_poll_user_press(void);

#ifdef __cplusplus
}
#endif
