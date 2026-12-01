#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "power_logic.h"

static void test_timeout_cycle_and_labels(void)
{
    assert(strcmp(power_format_timeout_zh(30U), "30秒") == 0);
    assert(strcmp(power_format_timeout_zh(60U), "1分钟") == 0);
    assert(strcmp(power_format_timeout_zh(900U), "15分钟") == 0);
    assert(strcmp(power_format_timeout_zh(999U), "1分钟") == 0);

    uint16_t t = 30U;
    uint16_t expected[7] = { 60U, 120U, 180U, 300U, 600U, 900U, 30U };
    for (int i = 0; i < 7; i++) {
        t = power_next_timeout_sec(t);
        assert(t == expected[i]);
    }
    assert(power_next_timeout_sec(42U) == 60U);
}

static void test_battery_and_runtime_formatting(void)
{
    char buf[40] = {0};

    power_format_battery_zh(false, false, -1, false, false, buf, sizeof(buf));
    assert(strcmp(buf, "检测中") == 0);

    power_format_battery_zh(true, false, -1, false, true, buf, sizeof(buf));
    assert(strcmp(buf, "外接供电") == 0);

    power_format_battery_zh(true, true, 78, true, true, buf, sizeof(buf));
    assert(strcmp(buf, "78% · 充电中") == 0);

    power_format_battery_zh(true, true, 100, false, true, buf, sizeof(buf));
    assert(strcmp(buf, "100% · 已充满") == 0);

    power_format_battery_zh(true, true, 82, false, true, buf, sizeof(buf));
    assert(strcmp(buf, "82% · 供电中") == 0);

    power_format_battery_zh(true, true, 64, false, false, buf, sizeof(buf));
    assert(strcmp(buf, "64%") == 0);

    power_format_runtime_zh(true, false, 0, 0U, buf, sizeof(buf));
    assert(strcmp(buf, "外接电源运行") == 0);

    power_format_runtime_zh(true, true, 1, 0U, buf, sizeof(buf));
    assert(strcmp(buf, "正在充电") == 0);

    power_format_runtime_zh(true, true, 2, 135U, buf, sizeof(buf));
    assert(strcmp(buf, "约 2小时15分") == 0);

    power_format_runtime_zh(true, true, 2, 42U, buf, sizeof(buf));
    assert(strcmp(buf, "约 42分钟") == 0);

    power_format_runtime_zh(true, true, 0, 0U, buf, sizeof(buf));
    assert(strcmp(buf, "续航估算中") == 0);
}

static void test_city_cycle_and_names(void)
{
    assert(strcmp(power_city_zh_name("guangzhou"), "广州") == 0);
    assert(strcmp(power_city_zh_name("hongkong"), "香港") == 0);
    assert(strcmp(power_city_zh_name("unknown"), "广州") == 0);

    const char *cur = "guangzhou";
    for (int i = 0; i < (int)POWER_CITY_PRESET_COUNT; i++) {
        cur = power_next_city_id(cur);
    }
    assert(strcmp(cur, "guangzhou") == 0);
}

int main(void)
{
    test_timeout_cycle_and_labels();
    test_battery_and_runtime_formatting();
    test_city_cycle_and_names();
    printf("test_power_settings_stage6: ALL PASSED\n");
    return 0;
}
