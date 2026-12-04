#pragma once

/*
 * 本地静态中国城市经纬度目录（用于 ShowAPI /3540-1 经纬度查天气）
 *
 * - 不依赖在线地理编码接口。
 * - 以本地选中城市中文名为权威显示名称，不被 API 英文地名覆盖。
 * - 默认城市：guangzhou（广州）。
 */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WEATHER_CITY_GROUP_PRD = 0,   /*!< 珠三角九市 */
    WEATHER_CITY_GROUP_MAJOR = 1, /*!< 全国主要城市（含港澳） */
} weather_city_group_t;

typedef struct {
    const char *id;
    const char *name_zh;
    const char *region_zh;
    weather_city_group_t group;
    double lat;
    double lon;
} weather_city_info_t;

size_t weather_city_count(void);
const weather_city_info_t *weather_city_at(size_t index);
const weather_city_info_t *weather_city_find_by_id(const char *city_id);
const weather_city_info_t *weather_city_default(void);
bool weather_city_is_in_catalog(const char *city_id);

#ifdef __cplusplus
}
#endif
