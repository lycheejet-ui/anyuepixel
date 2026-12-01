#pragma once

/*
 * 日历与黄历纯 C 引擎（无平台 / LVGL 依赖，可主机侧单元测试）
 *
 * - 内嵌经校验的 1900–2100 年（201 年）香港天文台位掩码农历查表，离线 100% 可靠。
 * - 提供 /v1/calendar 权威黄历宜忌 JSON 解析与日期键校验，绝不伪造宜忌内容。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "api_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CALENDAR_YEAR_MIN        1900
#define CALENDAR_YEAR_MAX        2100
#define CALENDAR_MAX_BODY_BYTES  (8U * 1024U)

typedef struct {
    int year;
    int month;
    int day;
    bool is_leap;
} calendar_lunar_date_t;

typedef enum {
    CALENDAR_READY = 0,               /*!< 公历、星期与离线农历计算就绪 */
    CALENDAR_DATA_ERROR = 1,          /*!< 系统时间无效或农历超出支持年份范围 */
} calendar_state_t;

typedef enum {
    CALENDAR_ALMANAC_UNAVAILABLE = 0, /*!< 未配置 / 离线 / 当日宜忌暂未同步 */
    CALENDAR_ALMANAC_LOADING,         /*!< 正在后台拉取当日宜忌 */
    CALENDAR_ALMANAC_OK,              /*!< 已获得与当日日期匹配的权威宜忌 */
} calendar_almanac_status_t;

typedef struct {
    calendar_almanac_status_t status;
    bool has_data;
    char date[16];
    api_almanac_t data;
} calendar_snapshot_t;

/**
 * @brief 公历转农历（支持 1900-01-31 至 2100-12-31）
 */
bool calendar_solar_to_lunar(int year, int month, int day, calendar_lunar_date_t *out);

/**
 * @brief 格式化中文农历日期串，例如 "农历十月廿三"、"农历闰六月初一"
 */
bool calendar_format_lunar_zh(int year, int month, int day, char *out, size_t out_size);

/**
 * @brief 将 struct tm.tm_wday (0..6) 映射为中文星期，越界返回 ""
 */
const char *calendar_weekday_zh(int tm_wday);

/**
 * @brief 从本地日历时间生成严格 YYYY-MM-DD 键
 */
bool calendar_date_key_from_tm(const struct tm *tm_val, char *out, size_t out_size);

/**
 * @brief 校验 YYYY-MM-DD 字符串是否合法公历日期
 */
bool calendar_is_valid_date_key(const char *date_str);

/**
 * @brief 解析 /v1/calendar JSON 响应并校验 UTF-8 与日期合法性
 */
bool calendar_parse_almanac_json(const char *body, size_t body_len, api_almanac_t *out);

#ifdef __cplusplus
}
#endif
