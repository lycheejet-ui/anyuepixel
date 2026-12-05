#pragma once

/*
 * 笑虾虾（Xiao Xia Xia）全屏吉祥物页面
 *
 * - 独占 Page 0 全屏（480×480，#0B1620 AMOLED 深海夜色底）。
 * - 使用内嵌 zlib 分帧压缩包 + PSRAM 单帧工作缓冲（204,800 B RGB565）按帧解码渲染。
 * - 左上角轻量化 Lv.N 胶囊 + 右上角自动隐藏粤语短句气泡 + QMI8658 10 Hz 摇晃检测。
 */

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建笑虾虾吉祥物主视图（占满 480×480 页面容器）
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_mascot_init(lv_obj_t *parent);

/**
 * @brief 启停视图动画、状态轮询与 IMU 摇晃检测定时器
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_mascot_set_active(bool active);

/**
 * @brief 处理全局手势仲裁派发的轻触互动
 */
void ui_mascot_on_tap(int32_t x, int32_t y);

#ifdef __cplusplus
}
#endif
