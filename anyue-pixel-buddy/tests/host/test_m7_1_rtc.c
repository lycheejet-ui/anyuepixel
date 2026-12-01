#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "board_rtc.h"
#include "time_sync.h"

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

int main(void)
{
    setenv("TZ", "CST-8", 1);
    tzset();

    /* 1. 有效 CST-8 时间（2026-11-30 09:00:00 CST -> UTC 2026-11-30 01:00:00 = 1796000400? 验算） */
    struct tm valid_tm = {
        .tm_year = 126, /* 2026 */
        .tm_mon = 10,   /* 11 月 */
        .tm_mday = 30,
        .tm_hour = 9,
        .tm_min = 0,
        .tm_sec = 0,
    };
    time_t epoch = 0;
    assert(time_sync_validate_rtc_tm(&valid_tm, true, &epoch) == true);
    assert((int64_t)epoch >= TIME_SYNC_VALID_EPOCH);

    /* 用 gmtime_r 反查 UTC 应为 2026-11-30 01:00:00 */
    struct tm utc_chk = {0};
    gmtime_r(&epoch, &utc_chk);
    assert(utc_chk.tm_year == 126 && utc_chk.tm_mon == 10 && utc_chk.tm_mday == 30 && utc_chk.tm_hour == 1);

    /* 2. OS 掉电标志无效 -> 拒绝 */
    assert(time_sync_validate_rtc_tm(&valid_tm, false, &epoch) == false);

    /* 3. 年份早于 2020 -> 拒绝 */
    struct tm old_tm = valid_tm;
    old_tm.tm_year = 100; /* 2000 */
    assert(time_sync_validate_rtc_tm(&old_tm, true, &epoch) == false);

    /* 4. 2 月 31 日非法日历（防止 mktime 跨月归一化误过） -> 拒绝 */
    struct tm feb31 = {
        .tm_year = 126,
        .tm_mon = 1,
        .tm_mday = 31,
        .tm_hour = 12,
        .tm_min = 0,
        .tm_sec = 0,
    };
    assert(time_sync_validate_rtc_tm(&feb31, true, &epoch) == false);

    /* 5. NULL -> 拒绝 */
    assert(time_sync_validate_rtc_tm(NULL, true, &epoch) == false);

    /* 6. RTC 写入节流与偏差判定（避免每秒高频写 I2C） */
    int64_t now_ep = (int64_t)epoch;
    assert(time_sync_should_write_rtc(false, now_ep, now_ep, now_ep) == true);  /* OS=1 必须写入 */
    assert(time_sync_should_write_rtc(true, now_ep, now_ep, 0) == true);        /* 首次写必须写入 */
    assert(time_sync_should_write_rtc(true, now_ep, now_ep + 1, now_ep) == false); /* <2s 跳过 */
    assert(time_sync_should_write_rtc(true, now_ep, now_ep + 2, now_ep) == true);  /* >=2s 回写 */
    assert(time_sync_should_write_rtc(true, now_ep + TIME_SYNC_RTC_PERIODIC_SEC,
                                      now_ep + TIME_SYNC_RTC_PERIODIC_SEC,
                                      now_ep) == true); /* 达 6h 周期回写 */

    /* 7. SNTP 失败退避曲线验证 */
    assert(time_sync_backoff_sec(1) == 30U);
    assert(time_sync_backoff_sec(2) == 60U);
    assert(time_sync_backoff_sec(3) == 120U);
    assert(time_sync_backoff_sec(4) == 300U);
    assert(time_sync_backoff_sec(5) == 600U);
    assert(time_sync_backoff_sec(10) == 600U);

    printf("test_m7_1_rtc: ALL PASSED\n");
    return 0;
}
