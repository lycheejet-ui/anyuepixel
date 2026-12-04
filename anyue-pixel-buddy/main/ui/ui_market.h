#pragma once

/*
 * 极简三层 A 股行情全屏页面（480×480）
 *
 * - 哑光深松岩渐变圆角卡片 + 严格三层排版：
 *     1. 左上：上证指数 + 000001；右上：状态点 + 状态词
 *     2. 屏幕中央：大号等宽当前指数价格（2 位小数）
 *     3. 价格下方：居中涨跌额与涨跌幅（A 股红涨绿跌、平盘中性灰）
 *     4. 底部辅助：最近获取 HH:MM 或清晰状态提示（绝不显示“交易所更新时间”）
 */

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建 Market 页面视图（需在持有 board_display_lock() 时调用）
 */
void ui_market_init(lv_obj_t *parent);

/**
 * @brief 通知后台服务页面进入/退出前台，并启停 UI 快照同步定时器
 */
void ui_market_set_active(bool active);

/**
 * @brief 处理全局手势派发的单击事件（第一阶段固定默认上证指数，不弹选股键盘且不绕过 5 分钟缓存限制）
 */
void ui_market_on_tap(int32_t x, int32_t y);

#ifdef __cplusplus
}
#endif
