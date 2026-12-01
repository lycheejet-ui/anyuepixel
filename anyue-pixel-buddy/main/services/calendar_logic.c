/*
 * 日历与黄历纯 C 引擎实现
 */

#include "calendar_logic.h"

#include <stdio.h>
#include <string.h>

#include "json_util.h"

/* 1900–2100 年农历压缩位掩码（与视觉基准脚本 render_weather_calendar.py 一致） */
static const uint32_t k_lunar_info[201] = {
    0x04BD8U, 0x04AE0U, 0x0A570U, 0x054D5U, 0x0D260U, 0x0D950U, 0x16554U, 0x056A0U, 0x09AD0U, 0x055D2U,
    0x04AE0U, 0x0A5B6U, 0x0A4D0U, 0x0D250U, 0x1D255U, 0x0B540U, 0x0D6A0U, 0x0ADA2U, 0x095B0U, 0x14977U,
    0x04970U, 0x0A4B0U, 0x0B4B5U, 0x06A50U, 0x06D40U, 0x1AB54U, 0x02B60U, 0x09570U, 0x052F2U, 0x04970U,
    0x06566U, 0x0D4A0U, 0x0EA50U, 0x06E95U, 0x05AD0U, 0x02B60U, 0x186E3U, 0x092E0U, 0x1C8D7U, 0x0C950U,
    0x0D4A0U, 0x1D8A6U, 0x0B550U, 0x056A0U, 0x1A5B4U, 0x025D0U, 0x092D0U, 0x0D2B2U, 0x0A950U, 0x0B557U,
    0x06CA0U, 0x0B550U, 0x15355U, 0x04DA0U, 0x0A5B0U, 0x14573U, 0x052B0U, 0x0A9A8U, 0x0E950U, 0x06AA0U,
    0x0AEA6U, 0x0AB50U, 0x04B60U, 0x0AAE4U, 0x0A570U, 0x05260U, 0x0F263U, 0x0D950U, 0x05B57U, 0x056A0U,
    0x096D0U, 0x04DD5U, 0x04AD0U, 0x0A4D0U, 0x0D4D4U, 0x0D250U, 0x0D558U, 0x0B540U, 0x0B6A0U, 0x195A6U,
    0x095B0U, 0x049B0U, 0x0A974U, 0x0A4B0U, 0x0B27AU, 0x06A50U, 0x06D40U, 0x0AF46U, 0x0AB60U, 0x09570U,
    0x04AF5U, 0x04970U, 0x064B0U, 0x074A3U, 0x0EA50U, 0x06B58U, 0x055C0U, 0x0AB60U, 0x096D5U, 0x092E0U,
    0x0C960U, 0x0D954U, 0x0D4A0U, 0x0DA50U, 0x07552U, 0x056A0U, 0x0ABB7U, 0x025D0U, 0x092D0U, 0x0CAB5U,
    0x0A950U, 0x0B4A0U, 0x0BAA4U, 0x0AD50U, 0x055D9U, 0x04BA0U, 0x0A5B0U, 0x15176U, 0x052B0U, 0x0A930U,
    0x07954U, 0x06AA0U, 0x0AD50U, 0x05B52U, 0x04B60U, 0x0A6E6U, 0x0A4E0U, 0x0D260U, 0x0EA65U, 0x0D530U,
    0x05AA0U, 0x076A3U, 0x096D0U, 0x04AFBU, 0x04AD0U, 0x0A4D0U, 0x1D0B6U, 0x0D250U, 0x0D520U, 0x0DD45U,
    0x0B5A0U, 0x056D0U, 0x055B2U, 0x049B0U, 0x0A577U, 0x0A4B0U, 0x0AA50U, 0x1B255U, 0x06D20U, 0x0ADA0U,
    0x14B63U, 0x09370U, 0x049F8U, 0x04970U, 0x064B0U, 0x168A6U, 0x0EA50U, 0x06B20U, 0x1A6C4U, 0x0AAE0U,
    0x0A2E0U, 0x0D2E3U, 0x0C960U, 0x0D557U, 0x0D4A0U, 0x0DA50U, 0x05D55U, 0x056A0U, 0x0A6D0U, 0x055D4U,
    0x052D0U, 0x0A9B8U, 0x0A950U, 0x0B4A0U, 0x0B6A6U, 0x0AD50U, 0x055A0U, 0x0ABA4U, 0x0A5B0U, 0x052B0U,
    0x0B273U, 0x06930U, 0x07337U, 0x06AA0U, 0x0AD50U, 0x14B55U, 0x04B60U, 0x0A570U, 0x054E4U, 0x0D160U,
    0x0E968U, 0x0D520U, 0x0DAA0U, 0x16AA6U, 0x056D0U, 0x04AE0U, 0x0A9D4U, 0x0A2D0U, 0x0D150U, 0x0F252U,
    0x0D520U,
};

static const char *const k_lunar_months[12] = {
    "正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"
};
static const char *const k_lunar_days_prefix[4] = { "初", "十", "廿", "三" };
static const char *const k_lunar_digits[11] = {
    "日", "一", "二", "三", "四", "五", "六", "七", "八", "九", "十"
};
static const char *const k_weekdays[7] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"
};

static bool is_solar_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static int solar_month_days(int y, int m)
{
    static const uint8_t k_mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12) {
        return 0;
    }
    if (m == 2 && is_solar_leap(y)) {
        return 29;
    }
    return k_mdays[m - 1];
}

static int64_t days_from_civil(int y, int m, int d)
{
    y -= (m <= 2) ? 1 : 0;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153U * (unsigned)(m + (m > 2 ? -3 : 9)) + 2U) / 5U + (unsigned)d - 1U;
    unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return (int64_t)era * 146097LL + (int64_t)doe - 719468LL;
}

static int lunar_leap_month(int year)
{
    return (int)(k_lunar_info[year - CALENDAR_YEAR_MIN] & 0xFU);
}

static int lunar_leap_days(int year)
{
    if (lunar_leap_month(year) != 0) {
        return (k_lunar_info[year - CALENDAR_YEAR_MIN] & 0x10000U) ? 30 : 29;
    }
    return 0;
}

static int lunar_month_days(int year, int month)
{
    return (k_lunar_info[year - CALENDAR_YEAR_MIN] & (0x10000U >> month)) ? 30 : 29;
}

static int lunar_year_days(int year)
{
    int sum = 348;
    uint32_t info = k_lunar_info[year - CALENDAR_YEAR_MIN];
    for (uint32_t mask = 0x8000U; mask > 0x8U; mask >>= 1) {
        if ((info & mask) != 0U) {
            sum += 1;
        }
    }
    return sum + lunar_leap_days(year);
}

bool calendar_solar_to_lunar(int year, int month, int day, calendar_lunar_date_t *out)
{
    if (out == NULL || year < CALENDAR_YEAR_MIN || year > CALENDAR_YEAR_MAX) {
        return false;
    }
    int m_days = solar_month_days(year, month);
    if (m_days == 0 || day < 1 || day > m_days) {
        return false;
    }

    int64_t offset = days_from_civil(year, month, day) - days_from_civil(1900, 1, 31);
    if (offset < 0) {
        return false;
    }

    int lunar_year = CALENDAR_YEAR_MIN;
    while (lunar_year <= CALENDAR_YEAR_MAX && offset > 0) {
        int ydays = lunar_year_days(lunar_year);
        if (offset < ydays) {
            break;
        }
        offset -= ydays;
        lunar_year++;
    }
    if (lunar_year > CALENDAR_YEAR_MAX) {
        return false;
    }

    int leap = lunar_leap_month(lunar_year);
    for (int lunar_month = 1; lunar_month <= 12; lunar_month++) {
        int md = lunar_month_days(lunar_year, lunar_month);
        if (offset < md) {
            out->year = lunar_year;
            out->month = lunar_month;
            out->day = (int)offset + 1;
            out->is_leap = false;
            return true;
        }
        offset -= md;

        if (lunar_month == leap) {
            int ld = lunar_leap_days(lunar_year);
            if (offset < ld) {
                out->year = lunar_year;
                out->month = lunar_month;
                out->day = (int)offset + 1;
                out->is_leap = true;
                return true;
            }
            offset -= ld;
        }
    }

    return false;
}

bool calendar_format_lunar_zh(int year, int month, int day, char *out, size_t out_size)
{
    if (out == NULL || out_size == 0U) {
        return false;
    }

    calendar_lunar_date_t lunar = {0};
    if (!calendar_solar_to_lunar(year, month, day, &lunar)) {
        out[0] = '\0';
        return false;
    }

    const char *m_str = k_lunar_months[lunar.month - 1];
    char d_buf[16] = {0};
    if (lunar.day == 10) {
        snprintf(d_buf, sizeof(d_buf), "初十");
    } else if (lunar.day == 20) {
        snprintf(d_buf, sizeof(d_buf), "二十");
    } else if (lunar.day == 30) {
        snprintf(d_buf, sizeof(d_buf), "三十");
    } else {
        int ten = lunar.day / 10;
        int unit = lunar.day % 10;
        if (ten < 0 || ten > 3 || unit < 0 || unit > 10) {
            out[0] = '\0';
            return false;
        }
        snprintf(d_buf, sizeof(d_buf), "%s%s", k_lunar_days_prefix[ten], k_lunar_digits[unit]);
    }

    int written = snprintf(out, out_size, "农历%s%s月%s",
                           lunar.is_leap ? "闰" : "",
                           m_str,
                           d_buf);
    return written > 0 && (size_t)written < out_size;
}

const char *calendar_weekday_zh(int tm_wday)
{
    if (tm_wday < 0 || tm_wday > 6) {
        return "";
    }
    return k_weekdays[tm_wday];
}

bool calendar_date_key_from_tm(const struct tm *tm_val, char *out, size_t out_size)
{
    if (tm_val == NULL || out == NULL || out_size < 11U) {
        return false;
    }
    int year = tm_val->tm_year + 1900;
    int month = tm_val->tm_mon + 1;
    int day = tm_val->tm_mday;
    int md = solar_month_days(year, month);
    if (year < CALENDAR_YEAR_MIN || year > CALENDAR_YEAR_MAX || md == 0 || day < 1 || day > md) {
        return false;
    }
    int written = snprintf(out, out_size, "%04d-%02d-%02d", year, month, day);
    return written == 10 && (size_t)written < out_size;
}

bool calendar_is_valid_date_key(const char *date_str)
{
    if (date_str == NULL || strlen(date_str) != 10U) {
        return false;
    }
    if (date_str[4] != '-' || date_str[7] != '-') {
        return false;
    }
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            continue;
        }
        if (date_str[i] < '0' || date_str[i] > '9') {
            return false;
        }
    }
    int year = (date_str[0] - '0') * 1000 + (date_str[1] - '0') * 100 +
               (date_str[2] - '0') * 10 + (date_str[3] - '0');
    int month = (date_str[5] - '0') * 10 + (date_str[6] - '0');
    int day = (date_str[8] - '0') * 10 + (date_str[9] - '0');
    int md = solar_month_days(year, month);
    return year >= CALENDAR_YEAR_MIN && year <= CALENDAR_YEAR_MAX &&
           md > 0 && day >= 1 && day <= md;
}

bool calendar_parse_almanac_json(const char *body, size_t body_len, api_almanac_t *out)
{
    if (out == NULL) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, CALENDAR_MAX_BODY_BYTES);
    if (root == NULL) {
        return false;
    }

    api_almanac_t parsed = {0};
    bool ok = json_util_get_string(root, "date", parsed.date, sizeof(parsed.date), false) &&
              json_util_get_string(root, "yi", parsed.yi, sizeof(parsed.yi), false) &&
              json_util_get_string(root, "ji", parsed.ji, sizeof(parsed.ji), false) &&
              calendar_is_valid_date_key(parsed.date);

    cJSON_Delete(root);

    if (!ok) {
        return false;
    }

    *out = parsed;
    return true;
}
