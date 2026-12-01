/*
 * 电源与设置中文展示纯 C 逻辑实现
 */

#include "power_logic.h"

#include <stdio.h>
#include <string.h>

static const uint16_t k_timeouts[] = { 30U, 60U, 120U, 180U, 300U, 600U, 900U };
static const char *const k_timeout_labels[] = {
    "30秒", "1分钟", "2分钟", "3分钟", "5分钟", "10分钟", "15分钟"
};

typedef struct {
    const char *id;
    const char *zh;
} power_city_entry_t;

static const power_city_entry_t k_cities[POWER_CITY_PRESET_COUNT] = {
    { "guangzhou", "广州" },
    { "shenzhen",  "深圳" },
    { "beijing",   "北京" },
    { "shanghai",  "上海" },
    { "hangzhou",  "杭州" },
    { "chengdu",   "成都" },
    { "wuhan",     "武汉" },
    { "hongkong",  "香港" },
};

const char *power_format_timeout_zh(uint16_t timeout_sec)
{
    for (size_t i = 0; i < sizeof(k_timeouts) / sizeof(k_timeouts[0]); i++) {
        if (k_timeouts[i] == timeout_sec) {
            return k_timeout_labels[i];
        }
    }
    return "1分钟";
}

uint16_t power_next_timeout_sec(uint16_t current_sec)
{
    size_t n = sizeof(k_timeouts) / sizeof(k_timeouts[0]);
    for (size_t i = 0; i < n; i++) {
        if (k_timeouts[i] == current_sec) {
            return k_timeouts[(i + 1U) % n];
        }
    }
    return 60U;
}

void power_format_battery_zh(bool ready,
                             bool batt_connected,
                             int soc_percent,
                             bool charging,
                             bool vbus_in,
                             char *out,
                             size_t out_size)
{
    if (out == NULL || out_size == 0U) {
        return;
    }
    if (!ready) {
        snprintf(out, out_size, "检测中");
        return;
    }
    if (!batt_connected) {
        snprintf(out, out_size, "外接供电");
        return;
    }
    int soc = (soc_percent < 0) ? 0 : ((soc_percent > 100) ? 100 : soc_percent);
    if (charging) {
        snprintf(out, out_size, "%d%% · 充电中", soc);
    } else if (vbus_in && soc >= 98) {
        snprintf(out, out_size, "%d%% · 已充满", soc);
    } else if (vbus_in) {
        snprintf(out, out_size, "%d%% · 供电中", soc);
    } else {
        snprintf(out, out_size, "%d%%", soc);
    }
}

void power_format_runtime_zh(bool ready,
                             bool batt_connected,
                             int runtime_state,
                             uint32_t est_minutes,
                             char *out,
                             size_t out_size)
{
    if (out == NULL || out_size == 0U) {
        return;
    }
    if (!ready || !batt_connected) {
        snprintf(out, out_size, "外接电源运行");
        return;
    }
    /* 0 = ESTIMATING, 1 = CHARGING, 2 = VALID（与 power_runtime_state_t 对齐） */
    if (runtime_state == 1) {
        snprintf(out, out_size, "正在充电");
    } else if (runtime_state == 2) {
        if (est_minutes >= 60U) {
            uint32_t hrs = est_minutes / 60U;
            uint32_t mins = est_minutes % 60U;
            snprintf(out, out_size, "约 %u小时%u分", (unsigned)hrs, (unsigned)mins);
        } else {
            snprintf(out, out_size, "约 %u分钟", (unsigned)est_minutes);
        }
    } else {
        snprintf(out, out_size, "续航估算中");
    }
}

const char *power_city_zh_name(const char *city_id)
{
    if (city_id != NULL) {
        for (size_t i = 0; i < POWER_CITY_PRESET_COUNT; i++) {
            if (strcmp(k_cities[i].id, city_id) == 0) {
                return k_cities[i].zh;
            }
        }
    }
    return "广州";
}

const char *power_next_city_id(const char *current_city_id)
{
    if (current_city_id != NULL) {
        for (size_t i = 0; i < POWER_CITY_PRESET_COUNT; i++) {
            if (strcmp(k_cities[i].id, current_city_id) == 0) {
                return k_cities[(i + 1U) % POWER_CITY_PRESET_COUNT].id;
            }
        }
    }
    return k_cities[0].id;
}
