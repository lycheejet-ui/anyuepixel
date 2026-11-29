#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化官方 BSP 显示屏、触摸与背光
 *
 * @return lv_display_t* 成功返回 LVGL 显示句柄，失败返回 NULL
 */
lv_display_t *board_display_init(void);

/**
 * @brief 获取 LVGL 渲染互斥锁
 *
 * @param timeout_ms 超时时间（毫秒），传入 -1 表示永久等待
 * @return true  成功获取锁
 * @return false 获取锁失败或超时
 */
bool board_display_lock(int32_t timeout_ms);

/**
 * @brief 释放 LVGL 渲染互斥锁
 */
void board_display_unlock(void);

/**
 * @brief 设置屏幕亮度百分比
 *
 * @param brightness_percent 亮度百分比（0 ~ 100）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t board_display_set_brightness(int brightness_percent);

/**
 * @brief 获取当前屏幕亮度百分比
 *
 * @return int 当前亮度（0 ~ 100），未初始化返回 -1
 */
int board_display_get_brightness(void);

/**
 * @brief 进入息屏状态（关闭面板亮度并暂停 LVGL 渲染任务与动画节拍）
 *
 * @note 不可在持有 board_display_lock() 时调用
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t board_display_enter_off(void);

/**
 * @brief 从息屏状态唤醒（恢复 LVGL 渲染任务并恢复指定亮度）
 *
 * @param restore_brightness_percent 恢复后的亮度百分比（10 ~ 100）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t board_display_exit_off(int restore_brightness_percent);

#ifdef __cplusplus
}
#endif
