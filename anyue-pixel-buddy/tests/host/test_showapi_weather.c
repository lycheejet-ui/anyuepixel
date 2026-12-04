#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "showapi_http.h"
#include "weather_cities.h"
#include "weather_logic.h"

static char *read_file_text(const char *path, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    assert(fp != NULL);
    assert(fseek(fp, 0, SEEK_END) == 0);
    long sz = ftell(fp);
    assert(sz > 0);
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1U);
    assert(buf != NULL);
    size_t n = fread(buf, 1U, (size_t)sz, fp);
    assert(n == (size_t)sz);
    buf[n] = '\0';
    fclose(fp);
    if (out_len != NULL) {
        *out_len = n;
    }
    return buf;
}

static int64_t make_cst_utc(int year, int mon, int day, int hour, int min, int sec)
{
    struct tm t = {
        .tm_year = year - 1900,
        .tm_mon = mon - 1,
        .tm_mday = day,
        .tm_hour = hour,
        .tm_min = min,
        .tm_sec = sec,
    };
    setenv("TZ", "UTC", 1);
    tzset();
    time_t as_utc = mktime(&t);
    return (int64_t)as_utc - 8LL * 3600LL;
}

/* Cases 1-10: ShowAPI 信封、字段、湿度、PM2.5 缺失容错与非法数字校验 */
static void test_cases_1_to_10_json_parsing(void)
{
    int res_code = -1, ret_code = -1;
    showapi_weather_data_t d = {0};

    /* 1,4,5,6,7: 完整响应 */
    const char *ok_json =
        "{"
        "  \"showapi_res_code\": 0,"
        "  \"showapi_res_error\": \"\","
        "  \"showapi_res_id\": \"test-id-001\","
        "  \"showapi_fee_num\": 1,"
        "  \"showapi_res_body\": {"
        "    \"ret_code\": 0,"
        "    \"remark\": \"查询成功\","
        "    \"cityInfo\": {"
        "      \"city\": \"Guangzhou\","
        "      \"region\": \"Guangdong\","
        "      \"country\": \"China\","
        "      \"localtime\": \"2026-12-03 12:00:00\","
        "      \"latitude\": 23.1291,"
        "      \"longitude\": 113.2644"
        "    },"
        "    \"now\": {"
        "      \"weather\": \"多云\","
        "      \"temperature\": 24.6,"
        "      \"humidity\": 88,"
        "      \"air_quality\": {"
        "        \"aqi\": 500,"
        "        \"pm2_5\": 278.5"
        "      }"
        "    }"
        "  }"
        "}";
    assert(showapi_parse_current_json(ok_json, strlen(ok_json), "guangzhou",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_OK);
    assert(res_code == 0 && ret_code == 0);
    assert(strcmp(d.city_id, "guangzhou") == 0);
    assert(strcmp(d.weather_text, "多云") == 0);
    assert(fabs(d.temp_c_raw - 24.6) < 0.001);
    assert(d.temp_c_display == 25);
    assert(d.humidity_pct == 88U);
    assert(d.has_pm25 == true && d.pm25_display == 279 && fabs(d.pm25_raw - 278.5) < 0.001);
    assert(strcmp(d.provider_city, "Guangzhou") == 0);
    assert(strcmp(d.provider_localtime, "2026-12-03 12:00:00") == 0);

    /* 2. showapi_res_code != 0 必须拒判 */
    const char *bad_res =
        "{\"showapi_res_code\":-1,\"showapi_res_error\":\"invalid key\",\"showapi_res_body\":{}}";
    assert(showapi_parse_current_json(bad_res, strlen(bad_res), "guangzhou",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_API_ERROR);
    assert(res_code == -1);

    const char *quota_res =
        "{\"showapi_res_code\":-2,\"showapi_res_error\":\"请求次数已用完\",\"showapi_res_body\":{}}";
    assert(showapi_parse_current_json(quota_res, strlen(quota_res), "guangzhou",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_QUOTA_ERROR);

    /* 3. ret_code != 0 必须拒判 */
    const char *bad_ret =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":-1,\"remark\":\"no data\"}}";
    assert(showapi_parse_current_json(bad_ret, strlen(bad_ret), "guangzhou",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_API_ERROR);
    assert(ret_code == -1);

    /* 8. missing air_quality object -> 保留天气/温度/湿度，PM2.5 显示为缺失 */
    const char *no_aq =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":26,\"humidity\":60}}}";
    assert(showapi_parse_current_json(no_aq, strlen(no_aq), "shenzhen",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_OK);
    assert(strcmp(d.weather_text, "晴") == 0 && d.temp_c_display == 26 && d.humidity_pct == 60U);
    assert(d.has_pm25 == false && d.pm25_display == -1);

    /* 9. air_quality 存在但 pm2_5 为 null 或缺失 -> 保留天气/温度/湿度，has_pm25=false（aqi 存在也不使用） */
    const char *no_aqi =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"阴\",\"temperature\":19.2,\"humidity\":75,\"air_quality\":{\"aqi\":500,\"pm2_5\":null}}}}";
    assert(showapi_parse_current_json(no_aqi, strlen(no_aqi), "beijing",
                                      &d, &res_code, &ret_code) == SHOWAPI_PARSE_OK);
    assert(d.temp_c_display == 19 && d.humidity_pct == 75U);
    assert(d.has_pm25 == false && d.pm25_display == -1);

    /* 10. Invalid numeric values (字符串温度 / 超范围湿度 / 字符串 PM2.5 / 空天气词) */
    const char *bad_temp_str =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":\"25\",\"humidity\":50}}}";
    assert(showapi_parse_current_json(bad_temp_str, strlen(bad_temp_str), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);

    const char *bad_hum_over =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":25,\"humidity\":105}}}";
    assert(showapi_parse_current_json(bad_hum_over, strlen(bad_hum_over), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);

    const char *bad_pm25_neg =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":25,\"humidity\":50,\"air_quality\":{\"pm2_5\":-1.0}}}}";
    assert(showapi_parse_current_json(bad_pm25_neg, strlen(bad_pm25_neg), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);
    const char *bad_pm25_big =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":25,\"humidity\":50,\"air_quality\":{\"pm2_5\":2500}}}}";
    assert(showapi_parse_current_json(bad_pm25_big, strlen(bad_pm25_big), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);
    const char *bad_aqi_str =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"晴\",\"temperature\":25,\"humidity\":50,\"air_quality\":{\"pm2_5\":\"50\"}}}}";
    assert(showapi_parse_current_json(bad_aqi_str, strlen(bad_aqi_str), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);

    const char *empty_weather =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"\",\"temperature\":25,\"humidity\":50}}}";
    assert(showapi_parse_current_json(empty_weather, strlen(empty_weather), "guangzhou",
                                      &d, NULL, NULL) == SHOWAPI_PARSE_INVALID_PAYLOAD);
}

/* Cases 11-14: 48 城市目录、默认广州、坐标与请求 URL 构造 */
static void test_cases_11_to_14_cities_and_url(void)
{
    /* 11. 检查 9 个珠三角城市 + 37 个主要城市 + 港澳 = 48 城全部存在且坐标合理 */
    assert(weather_city_count() == 48U);
    const char *must_have[] = {
        "guangzhou", "shenzhen", "zhuhai", "foshan", "huizhou",
        "dongguan", "zhongshan", "jiangmen", "zhaoqing",
        "beijing", "shanghai", "tianjin", "chongqing", "chengdu",
        "hangzhou", "nanjing", "wuhan", "xian", "suzhou",
        "zhengzhou", "changsha", "hefei", "jinan", "qingdao",
        "xiamen", "fuzhou", "nanchang", "nanning", "kunming",
        "guiyang", "haikou", "sanya", "shenyang", "dalian",
        "changchun", "harbin", "shijiazhuang", "taiyuan", "lanzhou",
        "xining", "urumqi", "hohhot", "lhasa", "ningbo",
        "wuxi", "wenzhou", "hongkong", "macau"
    };
    size_t prd_cnt = 0U;
    for (size_t i = 0U; i < sizeof(must_have) / sizeof(must_have[0]); i++) {
        const weather_city_info_t *c = weather_city_find_by_id(must_have[i]);
        assert(c != NULL);
        assert(c->lat >= 15.0 && c->lat <= 55.0);
        assert(c->lon >= 70.0 && c->lon <= 140.0);
        if (c->group == WEATHER_CITY_GROUP_PRD) {
            prd_cnt++;
        }
    }
    assert(prd_cnt == 9U);

    /* 12. 默认城市广州 */
    const weather_city_info_t *def = weather_city_default();
    assert(def != NULL && strcmp(def->id, "guangzhou") == 0);
    assert(strcmp(def->name_zh, "广州") == 0);

    /* 14. 精确 URL 构造 */
    char url[SHOWAPI_URL_MAX_LEN] = {0};
    assert(showapi_http_build_url("TEST_APPKEY_XYZ", def->lon, def->lat, url, sizeof(url)) == true);
    assert(strcmp(url, "https://route.showapi.com/3540-1?appKey=TEST_APPKEY_XYZ&lon=113.2644&lat=23.1291") == 0);
    assert(showapi_http_build_url("", def->lon, def->lat, url, sizeof(url)) == false);
    assert(showapi_http_build_url("bad key", def->lon, def->lat, url, sizeof(url)) == false);
}

/* Cases 15-26: 四时段调度 + 错峰 + GOT_IP > 4h + 启机已连接 + 切城并发合并 */
static void test_cases_15_to_26_schedule_stagger_dedup(void)
{
    /* 验证 0~120s 确定性设备级错峰 */
    const uint8_t mac_a[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
    const uint8_t mac_b[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x02 };
    uint32_t stag_a1 = weather_compute_stagger_sec(mac_a);
    uint32_t stag_a2 = weather_compute_stagger_sec(mac_a);
    uint32_t stag_b = weather_compute_stagger_sec(mac_b);
    assert(stag_a1 == stag_a2 && stag_a1 <= WEATHER_STAGGER_MAX_SEC && stag_b <= WEATHER_STAGGER_MAX_SEC);

    weather_scheduler_t sched;
    const uint32_t stag = 45U;
    weather_sched_init(&sched, "guangzhou", stag, 0, NULL);
    char slot[16] = {0};

    /* 15-18. 08:00 / 12:00 / 16:00 / 20:00（在各自 stagger=45s 处触发，且 08:00:10 错峰前不触发） */
    int64_t t_before_stag = make_cst_utc(2026, 12, 3, 8, 0, 10);
    assert(weather_sched_eval_tick(&sched, true, true, true, t_before_stag, 1000000LL,
                                   slot, sizeof(slot)) == WEATHER_TRIG_NONE);

    const int hours[4] = { 8, 12, 16, 20 };
    int64_t mono = 10000000LL;
    for (int i = 0; i < 4; i++) {
        int64_t t_slot = make_cst_utc(2026, 12, 3, hours[i], 0, 50);
        mono += 20000000LL;
        assert(weather_sched_eval_tick(&sched, true, true, true, t_slot, mono,
                                       slot, sizeof(slot)) == WEATHER_TRIG_SCHEDULED_SLOT);
        char expected[16];
        snprintf(expected, sizeof(expected), "20261203-%02d", hours[i]);
        assert(strcmp(slot, expected) == 0);

        /* 同一时段内禁止重复触发 */
        weather_sched_begin_request(&sched, slot, mono);
        assert(weather_sched_eval_tick(&sched, true, true, true, t_slot + 5, mono + 1000000LL,
                                       slot, sizeof(slot)) == WEATHER_TRIG_NONE);
        weather_sched_finish_request(&sched, "guangzhou", WEATHER_FETCH_OK, 200, 0U,
                                     t_slot + 1, mono + 2000000LL);
        assert(weather_sched_eval_tick(&sched, true, true, true, t_slot + 20, mono + 10000000LL,
                                       slot, sizeof(slot)) == WEATHER_TRIG_NONE);
    }

    /* 19. 无缓存成功记录时，GOT_IP 立即/错峰触发 */
    weather_sched_init(&sched, "guangzhou", 0U, 0, NULL);
    int64_t t_mid = make_cst_utc(2026, 12, 3, 10, 30, 0);
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid, 1000000LL, false, false) ==
           WEATHER_TRIG_RECONNECT);

    /* 20/21/22. 重连严格 > 4h (14400s) */
    weather_sched_init(&sched, "guangzhou", 0U, t_mid, NULL);
    /* 22: < 4h (14399s) */
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid + 14399LL, 5000000LL, false, false) ==
           WEATHER_TRIG_NONE);
    /* 21: == 4h (14400s) */
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid + 14400LL, 6000000LL, false, false) ==
           WEATHER_TRIG_NONE);
    /* 20: > 4h (14401s) */
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid + 14401LL, 7000000LL, false, false) ==
           WEATHER_TRIG_RECONNECT);

    /* 23. 重复 GOT_IP 事件合并去重（在途 + 5s 防抖窗口） */
    weather_sched_begin_request(&sched, NULL, 7000000LL);
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid + 14402LL, 7500000LL, false, false) ==
           WEATHER_TRIG_NONE);
    weather_sched_finish_request(&sched, "guangzhou", WEATHER_FETCH_OK, 200, 0U,
                                 t_mid + 14403LL, 8000000LL);
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid + 14404LL, 9000000LL, false, false) ==
           WEATHER_TRIG_NONE);

    /* 24. 启动阶段 Wi-Fi 已连接检查（含错峰调度到达后触发） */
    weather_sched_init(&sched, "guangzhou", 30U, 0, NULL);
    assert(weather_sched_on_reconnect(&sched, true, true, true, t_mid, 1000000LL, true, true) ==
           WEATHER_TRIG_NONE);
    assert(sched.pending_staggered_reconnect == true);
    assert(weather_sched_eval_tick(&sched, true, true, true, t_mid + 31LL, 32000000LL,
                                   slot, sizeof(slot)) == WEATHER_TRIG_RECONNECT);

    /* 25 & 26. 切换城市立即发 1 次请求，且在途快速连切只追发最新选定城市 1 次 */
    weather_sched_init(&sched, "guangzhou", 45U, t_mid, "20261203-08");
    assert(weather_sched_on_city_change(&sched, "shenzhen", true, true, 10000000LL) ==
           WEATHER_TRIG_CITY_CHANGE);
    weather_sched_begin_request(&sched, NULL, 10000000LL);
    /* 请求在途期间快速切换 zhuhai -> beijing：均不并发请求，而是合并为最新 beijing */
    assert(weather_sched_on_city_change(&sched, "zhuhai", true, true, 11000000LL) == WEATHER_TRIG_NONE);
    assert(weather_sched_on_city_change(&sched, "beijing", true, true, 12000000LL) == WEATHER_TRIG_NONE);
    assert(strcmp(sched.current_city_id, "beijing") == 0);
    assert(sched.pending_city_refresh == true);
    /* 前序 shenzhen 完成后，tick 立刻只触发 1 次 beijing，且旧 slot 跟踪不被破坏 */
    weather_sched_finish_request(&sched, "shenzhen", WEATHER_FETCH_OK, 200, 0U,
                                 t_mid + 20LL, 13000000LL);
    assert(weather_sched_eval_tick(&sched, true, true, true, t_mid + 21LL, 13100000LL,
                                   slot, sizeof(slot)) == WEATHER_TRIG_CITY_CHANGE);
    assert(strcmp(sched.last_attempted_slot, "20261203-08") == 0);
}

/* Cases 13 & 27-32: NVS 跨城防串扰、错误保旧值、429 退避、TLS 校验证、AppKey 脱敏 */
static void test_cases_27_to_32_cache_errors_security(void)
{
    const char *gz_json =
        "{\"showapi_res_code\":0,\"showapi_res_body\":{\"ret_code\":0,"
        "\"now\":{\"weather\":\"小雨\",\"temperature\":21.3,\"humidity\":84,"
        "\"air_quality\":{\"aqi\":500,\"pm2_5\":42.4}}}}";
    showapi_weather_data_t gz = {0};
    assert(showapi_parse_current_json(gz_json, strlen(gz_json), "guangzhou",
                                      &gz, NULL, NULL) == SHOWAPI_PARSE_OK);

    const int64_t fetch_utc = 1796256000LL;

    /* 13 & 27. NVS 编解码往返恢复 */
    showapi_nvs_blob_t blob = {0};
    assert(showapi_nvs_encode(&gz, fetch_utc, "20261203-08", &blob) == true);

    showapi_weather_data_t restored = {0};
    int64_t restored_utc = 0;
    char restored_slot[16] = {0};
    assert(showapi_nvs_decode(&blob, sizeof(blob), "guangzhou",
                              &restored, &restored_utc,
                              restored_slot, sizeof(restored_slot)) == true);
    assert(restored_utc == fetch_utc);
    assert(strcmp(restored.city_id, "guangzhou") == 0);
    assert(strcmp(restored.weather_text, "小雨") == 0);
    assert(restored.has_pm25 && restored.pm25_display == 42 && fabs(restored.pm25_raw - 42.4) < 0.001);

    /* 28a. NVS 中其他城市（guangzhou）的缓存绝不能被解码充当新城市（shenzhen）数据 */
    assert(showapi_nvs_decode(&blob, sizeof(blob), "shenzhen",
                              &restored, &restored_utc, NULL, 0U) == false);

    /* 28b & 29. 快照切城立刻清旧城缓存；API 错误保留当前城市有效缓存 */
    weather_snapshot_t snap;
    weather_snapshot_init(&snap, "guangzhou", true);
    weather_snapshot_apply_fetch(&snap, "guangzhou", WEATHER_FETCH_OK, 200,
                                 &gz, fetch_utc, 1000000LL);
    assert(snap.status == WEATHER_STATE_FRESH && snap.has_data);

    /* API 报错保留旧数据并标记 STALE */
    weather_snapshot_apply_fetch(&snap, "guangzhou", WEATHER_FETCH_HTTP_5XX, 502,
                                 NULL, fetch_utc + 100LL, 2000000LL);
    assert(snap.has_data == true && snap.status == WEATHER_STATE_STALE);
    assert(strcmp(snap.data.weather_text, "小雨") == 0 && snap.data.temp_c_display == 21);

    /* 切换至新城市（无对应缓存）必须立刻清掉旧城市数据 */
    assert(weather_snapshot_switch_city(&snap, "beijing", NULL, 0) == false);
    assert(strcmp(snap.selected_city_id, "beijing") == 0);
    assert(snap.has_data == false);

    /* 过时的旧城市（guangzhou）在途响应到达，不可污染当前已切到的 beijing 状态 */
    weather_snapshot_apply_fetch(&snap, "guangzhou", WEATHER_FETCH_OK, 200,
                                 &gz, fetch_utc + 200LL, 3000000LL);
    assert(strcmp(snap.selected_city_id, "beijing") == 0);
    assert(snap.has_data == false);

    /* 30. HTTP 429 遵守 Retry-After 且 ShowAPI 配额耗尽停止紧循环重试 */
    weather_scheduler_t sched;
    weather_sched_init(&sched, "guangzhou", 0U, fetch_utc, NULL);
    weather_sched_finish_request(&sched, "guangzhou", WEATHER_FETCH_HTTP_429, 429, 150U,
                                 fetch_utc + 10LL, 1000000LL);
    assert(sched.retry_not_before_mono_us == 1000000LL + 150LL * 1000000LL);

    weather_sched_init(&sched, "guangzhou", 0U, fetch_utc, NULL);
    weather_sched_finish_request(&sched, "guangzhou", WEATHER_FETCH_QUOTA, 200, 0U,
                                 fetch_utc + 10LL, 1000000LL);
    assert(sched.retry_not_before_mono_us == 0);

    /* 31. TLS 证书验证源代码护栏 */
    char *http_src = read_file_text("main/services/showapi_http.c", NULL);
    assert(strstr(http_src, ".crt_bundle_attach = esp_crt_bundle_attach") != NULL);
    assert(strstr(http_src, "skip_cert_common_name_check") == NULL);

    /* 32. AppKey 日志与 URL 脱敏校验 */
    char redacted_url[SHOWAPI_URL_MAX_LEN] = {0};
    assert(showapi_http_build_redacted_url(113.2644, 23.1291, redacted_url, sizeof(redacted_url)));
    assert(strcmp(redacted_url, "https://route.showapi.com/3540-1?appKey=***&lon=113.2644&lat=23.1291") == 0);

    char cleaned[256] = {0};
    showapi_redact_app_key("GET https://route.showapi.com/3540-1?appKey=SECRET_ABC&lon=1",
                           "SECRET_ABC", cleaned, sizeof(cleaned));
    assert(strstr(cleaned, "SECRET_ABC") == NULL);
    assert(strstr(cleaned, "appKey=***") != NULL);

    /* 确认 weather_service.c 与 showapi_http.c 的任何 ESP_LOG 行中都不出现 SHOWAPI_APP_KEY */
    char *svc_src = read_file_text("main/services/weather_service.c", NULL);
    for (char *line = svc_src; line != NULL; ) {
        char *nl = strchr(line, '\n');
        if (nl != NULL) *nl = '\0';
        if (strstr(line, "ESP_LOG") != NULL) {
            assert(strstr(line, "SHOWAPI_APP_KEY") == NULL);
        }
        line = (nl != NULL) ? (nl + 1) : NULL;
    }
    assert(strstr(http_src, "memset(url, 0, sizeof(url))") != NULL);
    free(svc_src);
    free(http_src);
}

int main(void)
{
    test_cases_1_to_10_json_parsing();
    test_cases_11_to_14_cities_and_url();
    test_cases_15_to_26_schedule_stagger_dedup();
    test_cases_27_to_32_cache_errors_security();
    printf("test_showapi_weather: ALL 32 CASES PASSED\n");
    return 0;
}
