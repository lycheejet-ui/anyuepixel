#pragma once

/*
 * Weather & Calendar 双模式全屏页面（Page 1，480×480）
 *
 * - Weather（开机默认）：左上可点选城市 + 中央大温度与天气描述/图标 + 底部平衡双栏（湿度 / PM2.5）+ 更新时间。
 * - 城市选择器浮层：分「珠三角九市」与「全国主要城市」两大分组，共 48 城本地经纬度直连 ShowAPI。
 * - Calendar（单击卡片切换）：深墨青 + 香槟金配色 + 1900-2100 离线农历 + 权威黄历宜忌 + 零点自动翻日。
 */

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_weather_calendar_init(lv_obj_t *parent);

/**
 * @brief 启停后台轮询刷新定时器（仅刷新页面渲染，绝不发起额外网络请求）
 */
void ui_weather_calendar_set_active(bool active);

/**
 * @brief 处理全局手势仲裁派发的单击事件（点左上城市区弹出城市选择，其余区域切换 Weather ↔ Calendar）
 */
void ui_weather_calendar_on_tap(int32_t x, int32_t y);

/**
 * @brief 当前是否正打开城市选择浮层（供全局手势屏蔽使用）
 */
bool ui_weather_calendar_is_overlay_open(void);

#ifdef __cplusplus
}
#endif
