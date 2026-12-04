#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "board_rtc.h"
#include "json_util.h"
#include "time_sync.h"
#include "weather_logic.h"

/* board_rtc 最小桩 */
bool board_rtc_is_ready(void) { return false; }
esp_err_t board_rtc_get_time(struct tm *out_tm, bool *out_integrity_ok)
{
    (void)out_tm;
    (void)out_integrity_ok;
    return ESP_FAIL;
}
esp_err_t board_rtc_set_time(const struct tm *in_tm)
{
    (void)in_tm;
    return ESP_OK;
}

static void test_1_showapi_json_and_themes(void)
{
    const char *json =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"多云\",\"temperature\":26.2,\"humidity\":72,"
        "\"air_quality\":{\"aqi\":500,\"pm2_5\":48}}}}";

    showapi_weather_data_t w = {0};
    assert(showapi_parse_current_json(json, strlen(json), "guangzhou",
                                      &w, NULL, NULL) == SHOWAPI_PARSE_OK);
    assert(strcmp(w.weather_text, "多云") == 0);
    assert(w.temp_c_display == 26);
    assert(w.humidity_pct == 72U);
    assert(w.has_pm25 && w.pm25_display == 48);
    assert(weather_theme_from_description("晴") == WEATHER_THEME_SUNNY);
    assert(weather_theme_from_description("Clear") == WEATHER_THEME_SUNNY);
    assert(weather_theme_from_description("雷阵雨") == WEATHER_THEME_THUNDER);
    assert(weather_theme_from_description("小雪") == WEATHER_THEME_SNOWY);
}

static void test_2_rtc_recovery_and_backoff(void)
{
    setenv("TZ", "CST-8", 1);
    tzset();

    struct tm valid_tm = {
        .tm_year = 126,
        .tm_mon = 10,
        .tm_mday = 30,
        .tm_hour = 9,
        .tm_min = 30,
        .tm_sec = 0,
    };
    time_t epoch = 0;
    assert(time_sync_validate_rtc_tm(&valid_tm, true, &epoch) == true);
    assert((int64_t)epoch >= TIME_SYNC_VALID_EPOCH);
    assert(time_sync_validate_rtc_tm(&valid_tm, false, &epoch) == false);

    struct tm bad_tm = valid_tm;
    bad_tm.tm_mon = 1;
    bad_tm.tm_mday = 31;
    assert(time_sync_validate_rtc_tm(&bad_tm, true, &epoch) == false);

    assert(weather_backoff_delay_sec(1) == 30U);
    assert(weather_backoff_delay_sec(3) == 120U);
}

int main(void)
{
    test_1_showapi_json_and_themes();
    test_2_rtc_recovery_and_backoff();
    printf("test_weather_and_rtc: ALL PASSED\n");
    return 0;
}
