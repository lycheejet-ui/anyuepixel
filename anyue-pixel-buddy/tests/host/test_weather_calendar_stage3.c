#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "calendar_logic.h"
#include "weather_logic.h"

static void test_lunar_conversion_and_leap_boundaries(void)
{
    calendar_lunar_date_t d = {0};
    char buf[32] = {0};

    assert(calendar_solar_to_lunar(2024, 2, 10, &d) && d.year == 2024 && d.month == 1 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2025, 1, 29, &d) && d.year == 2025 && d.month == 1 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2026, 2, 17, &d) && d.year == 2026 && d.month == 1 && d.day == 1 && !d.is_leap);

    /* 2025 闰六月边界连续性（7/24 六月三十 -> 7/25 闰六月初一 -> 8/22 闰六月廿九 -> 8/23 七月初一） */
    assert(calendar_format_lunar_zh(2025, 7, 24, buf, sizeof(buf)) && strcmp(buf, "农历六月三十") == 0);
    assert(calendar_format_lunar_zh(2025, 7, 25, buf, sizeof(buf)) && strcmp(buf, "农历闰六月初一") == 0);
    assert(calendar_format_lunar_zh(2025, 8, 22, buf, sizeof(buf)) && strcmp(buf, "农历闰六月廿九") == 0);
    assert(calendar_format_lunar_zh(2025, 8, 23, buf, sizeof(buf)) && strcmp(buf, "农历七月初一") == 0);

    /* 2000-2100 春节、大小月与罕见闰月交叉校验 */
    assert(calendar_solar_to_lunar(2000, 2, 5, &d) && d.year == 2000 && d.month == 1 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2020, 5, 23, &d) && d.year == 2020 && d.month == 4 && d.day == 1 && d.is_leap);
    assert(calendar_solar_to_lunar(2023, 3, 22, &d) && d.year == 2023 && d.month == 2 && d.day == 1 && d.is_leap);
    assert(calendar_solar_to_lunar(2028, 1, 26, &d) && d.year == 2028 && d.month == 1 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2028, 6, 23, &d) && d.year == 2028 && d.month == 5 && d.day == 1 && d.is_leap);
    /* 2033 罕见闰冬月（十一月）与 2034 春节边界 */
    assert(calendar_solar_to_lunar(2033, 1, 31, &d) && d.year == 2033 && d.month == 1 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2033, 12, 22, &d) && d.year == 2033 && d.month == 11 && d.day == 1 && d.is_leap);
    assert(calendar_solar_to_lunar(2034, 1, 19, &d) && d.year == 2033 && d.month == 11 && d.day == 29 && d.is_leap);
    assert(calendar_solar_to_lunar(2034, 1, 20, &d) && d.year == 2033 && d.month == 12 && d.day == 1 && !d.is_leap);
    assert(calendar_solar_to_lunar(2034, 2, 19, &d) && d.year == 2034 && d.month == 1 && d.day == 1 && !d.is_leap);

    /* UTC+8 (CST-8) 跨午夜时区边界：2026-02-16 15:59:59 UTC vs 16:00:00 UTC (春节零点) */
    setenv("TZ", "CST-8", 1);
    tzset();
    time_t before_mid = 1771257599LL; /* 2026-02-16 23:59:59 CST */
    time_t at_mid = 1771257600LL;     /* 2026-02-17 00:00:00 CST = 春节正月初一 */
    struct tm tm_a = {0}, tm_b = {0};
    localtime_r(&before_mid, &tm_a);
    localtime_r(&at_mid, &tm_b);
    assert(tm_a.tm_year == 126 && tm_a.tm_mon == 1 && tm_a.tm_mday == 16 && tm_a.tm_hour == 23);
    assert(tm_b.tm_year == 126 && tm_b.tm_mon == 1 && tm_b.tm_mday == 17 && tm_b.tm_hour == 0);
    assert(calendar_format_lunar_zh(2026, 2, 17, buf, sizeof(buf)) && strcmp(buf, "农历正月初一") == 0);

    /* 默认展示日期与十/廿/三十边界（2026-12-01 = 十月廿三 => 11-18 初十, 11-28 二十, 12-08 三十） */
    assert(calendar_format_lunar_zh(2026, 12, 1, buf, sizeof(buf)) && strcmp(buf, "农历十月廿三") == 0);
    assert(calendar_format_lunar_zh(2026, 11, 18, buf, sizeof(buf)) && strcmp(buf, "农历十月初十") == 0);
    assert(calendar_format_lunar_zh(2026, 11, 28, buf, sizeof(buf)) && strcmp(buf, "农历十月二十") == 0);
    assert(calendar_format_lunar_zh(2026, 12, 8, buf, sizeof(buf)) && strcmp(buf, "农历十月三十") == 0);
    assert(calendar_format_lunar_zh(2100, 12, 31, buf, sizeof(buf)) && strcmp(buf, "农历腊月初一") == 0);

    /* 越界与非法公历日必须返回 false */
    assert(!calendar_solar_to_lunar(1900, 1, 30, &d));
    assert(!calendar_solar_to_lunar(2026, 2, 29, &d));
    assert(!calendar_solar_to_lunar(2101, 1, 1, &d));

    /* 星期与 YYYY-MM-DD */
    assert(strcmp(calendar_weekday_zh(2), "星期二") == 0);
    assert(strcmp(calendar_weekday_zh(7), "") == 0);
    assert(calendar_is_valid_date_key("2026-12-01"));
    assert(!calendar_is_valid_date_key("2026-02-29"));
    assert(!calendar_is_valid_date_key("2026/12/01"));
}

static void test_almanac_json_parsing(void)
{
    api_almanac_t a = {0};
    const char *ok_json = "{\"date\":\"2026-12-01\",\"yi\":\"祭祀 · 出行\",\"ji\":\"动土 · 安葬\"}";
    assert(calendar_parse_almanac_json(ok_json, strlen(ok_json), &a));
    assert(strcmp(a.date, "2026-12-01") == 0);
    assert(strcmp(a.yi, "祭祀 · 出行") == 0);
    assert(strcmp(a.ji, "动土 · 安葬") == 0);

    const char *bad_date = "{\"date\":\"2026-02-30\",\"yi\":\"出行\",\"ji\":\"动土\"}";
    assert(!calendar_parse_almanac_json(bad_date, strlen(bad_date), &a));

    const char *null_yi = "{\"date\":\"2026-12-01\",\"yi\":null,\"ji\":\"动土\"}";
    assert(!calendar_parse_almanac_json(null_yi, strlen(null_yi), &a));
}

static void test_weather_range_and_themes(void)
{
    api_weather_t w = {0};

    /* 1. 向后兼容旧响应（无 temp_max_c/temp_min_c） */
    const char *legacy =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"多云\",\"icon\":\"04d\","
        "\"temp_c\":26,\"feels_like_c\":28,\"humidity_pct\":72,\"updated_at\":1796054400}";
    assert(weather_parse_json(legacy, strlen(legacy), &w));
    assert(!w.has_range);

    /* 2. 新版带高低温范围 */
    const char *with_range =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":24,\"temp_max_c\":26,\"temp_min_c\":19,"
        "\"feels_like_c\":25,\"humidity_pct\":55,\"updated_at\":1796054400}";
    assert(weather_parse_json(with_range, strlen(with_range), &w));
    assert(w.has_range && w.temp_max_c == 26 && w.temp_min_c == 19);

    /* 3. 缺单边范围或 max < min 必须拒绝 */
    const char *half_range =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":24,\"temp_max_c\":26,\"feels_like_c\":25,\"humidity_pct\":55,\"updated_at\":1796054400}";
    assert(!weather_parse_json(half_range, strlen(half_range), &w));

    const char *inverted_range =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":24,\"temp_max_c\":18,\"temp_min_c\":26,"
        "\"feels_like_c\":25,\"humidity_pct\":55,\"updated_at\":1796054400}";
    assert(!weather_parse_json(inverted_range, strlen(inverted_range), &w));

    /* 4. 7 态主题映射 */
    assert(weather_theme_from_icon("01d") == WEATHER_THEME_SUNNY);
    assert(weather_theme_from_icon("02d") == WEATHER_THEME_CLOUDY);
    assert(weather_theme_from_icon("04d") == WEATHER_THEME_OVERCAST);
    assert(weather_theme_from_icon("10d") == WEATHER_THEME_RAINY);
    assert(weather_theme_from_icon("11d") == WEATHER_THEME_THUNDER);
    assert(weather_theme_from_icon("13d") == WEATHER_THEME_SNOWY);
    assert(weather_theme_from_icon("01n") == WEATHER_THEME_NIGHT);
    assert(weather_theme_from_icon("10n") == WEATHER_THEME_NIGHT);
    assert(weather_theme_from_icon(NULL) == WEATHER_THEME_CLOUDY);
}

int main(void)
{
    test_lunar_conversion_and_leap_boundaries();
    test_almanac_json_parsing();
    test_weather_range_and_themes();
    printf("test_weather_calendar_stage3: ALL PASSED\n");
    return 0;
}
