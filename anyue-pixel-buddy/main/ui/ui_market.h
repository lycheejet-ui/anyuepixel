#pragma once

/*
 * 极简三行股票行情全屏页面（Page 2，480×480）
 *
 * - 哑光深松岩渐变圆角卡片 + 严格三行留白排版：
 *     1. 名称 + 代码 + 右侧无框状态点与状态词
 *     2. 大号等宽主价格
 *     3. 涨跌额与涨跌幅（A/港红涨绿跌、美股绿涨红跌、平盘中性灰）
 * - 点击首行名称/代码热区唤起代码输入键盘与快捷切换面板，输入期间锁定全局滑屏手势。
 */

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建极简三行股票行情视图
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_market_init(lv_obj_t *parent);

/**
 * @brief 启停行情刷新定时器与后台轮询，失活时安全关闭键盘并解除手势锁
 *
 * @note 需在持有 board_display_lock() 时调用
 */
void ui_market_set_active(bool active);

/**
 * @brief 处理全局手势仲裁派发的单击事件（首行热区打开代码输入键盘）
 */
void ui_market_on_tap(int32_t x, int32_t y);

#ifdef __cplusplus
}
#endif
