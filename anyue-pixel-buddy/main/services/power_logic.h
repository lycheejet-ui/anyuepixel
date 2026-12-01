#pragma once

/*
 * 电源与设置中文展示纯 C 逻辑（无平台 / LVGL 依赖，可主机侧单元测试）
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POWER_CITY_PRESET_COUNT 8U

const char *power_format_timeout_zh(uint16_t timeout_sec);
uint16_t power_next_timeout_sec(uint16_t current_sec);

void power_format_battery_zh(bool ready,
                             bool batt_connected,
                             int soc_percent,
                             bool charging,
                             bool vbus_in,
                             char *out,
                             size_t out_size);

void power_format_runtime_zh(bool ready,
                             bool batt_connected,
                             int runtime_state,
                             uint32_t est_minutes,
                             char *out,
                             size_t out_size);

const char *power_city_zh_name(const char *city_id);
const char *power_next_city_id(const char *current_city_id);

#ifdef __cplusplus
}
#endif
