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

static void test_1_normal_weather_json(void)
{
    const char *json =
        "{"
        "  \"city\": \"guangzhou\","
        "  \"city_name\": \"广州\","
        "  \"condition\": \"多云\","
        "  \"icon\": \"04d\","
        "  \"temp_c\": 26,"
        "  \"feels_like_c\": 28,"
        "  \"humidity_pct\": 72,"
        "  \"updated_at\": 1796054400"
        "}";

    api_weather_t w = {0};
    assert(weather_parse_json(json, strlen(json), &w) == true);
    assert(strcmp(w.city, "guangzhou") == 0);
    assert(strcmp(w.city_name, "广州") == 0);
    assert(strcmp(w.condition, "多云") == 0);
    assert(strcmp(w.icon, "04d") == 0);
    assert(w.temp_c == 26);
    assert(w.feels_like_c == 28);
    assert(w.humidity_pct == 72);
    assert(w.updated_at == 1796054400LL);
}

static void test_2_missing_null_type_overflow_utf8_oversize(void)
{
    api_weather_t w = {0};

    /* 缺失 city_name */
    const char *missing_field =
        "{\"city\":\"guangzhou\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":25,\"feels_like_c\":25,\"humidity_pct\":60,\"updated_at\":1796054400}";
    assert(weather_parse_json(missing_field, strlen(missing_field), &w) == false);

    /* 字段为 null */
    const char *null_field =
        "{\"city\":\"guangzhou\",\"city_name\":null,\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":25,\"feels_like_c\":25,\"humidity_pct\":60,\"updated_at\":1796054400}";
    assert(weather_parse_json(null_field, strlen(null_field), &w) == false);

    /* 数值类型错误（字符串代替整数）与 bool 混充数值 */
    const char *wrong_type =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":\"25\",\"feels_like_c\":25,\"humidity_pct\":60,\"updated_at\":1796054400}";
    assert(weather_parse_json(wrong_type, strlen(wrong_type), &w) == false);

    const char *bool_num =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":true,\"feels_like_c\":25,\"humidity_pct\":60,\"updated_at\":1796054400}";
    assert(weather_parse_json(bool_num, strlen(bool_num), &w) == false);

    /* 湿度溢出 / 温度含小数 */
    const char *humidity_over =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":25,\"feels_like_c\":25,\"humidity_pct\":101,\"updated_at\":1796054400}";
    assert(weather_parse_json(humidity_over, strlen(humidity_over), &w) == false);

    const char *temp_float =
        "{\"city\":\"guangzhou\",\"city_name\":\"广州\",\"condition\":\"晴\",\"icon\":\"01d\","
        "\"temp_c\":25.5,\"feels_like_c\":25,\"humidity_pct\":60,\"updated_at\":1796054400}";
    assert(weather_parse_json(temp_float, strlen(temp_float), &w) == false);

    /* 非法 UTF-8（0xFF / 截断序列 / 代理区 ED A0 80） */
    char bad_utf8[256];
    int n = snprintf(bad_utf8, sizeof(bad_utf8),
                     "{\"city\":\"guangzhou\",\"city_name\":\"\xFF\xFE\",\"condition\":\"晴\","
                     "\"icon\":\"01d\",\"temp_c\":25,\"feels_like_c\":25,\"humidity_pct\":60,"
                     "\"updated_at\":1796054400}");
    assert(weather_parse_json(bad_utf8, (size_t)n, &w) == false);
    assert(json_util_is_valid_utf8("广州", strlen("广州")) == true);
    assert(json_util_is_valid_utf8("\xED\xA0\x80", 3) == false);

    /* 非法根节点（JSON 数组） */
    const char *arr = "[1,2,3]";
    assert(weather_parse_json(arr, strlen(arr), &w) == false);

    /* 超出 8 KB 上限 */
    char huge[WEATHER_MAX_BODY_BYTES + 16];
    memset(huge, ' ', sizeof(huge));
    memcpy(huge, "{\"a\":1}", 7);
    assert(json_util_parse_object(huge, WEATHER_MAX_BODY_BYTES + 1U, WEATHER_MAX_BODY_BYTES) == NULL);
    assert(weather_classify_http_result(0, 200, true, false, true) == WEATHER_FETCH_PARSE);

    /* json_util_get_bool 类型校验（true/false 正常，字符串/数字/null 拒绝） */
    const char *bool_json = "{\"ok\":true,\"no\":false,\"str\":\"true\",\"num\":1,\"nil\":null}";
    cJSON *broot = json_util_parse_object(bool_json, strlen(bool_json), WEATHER_MAX_BODY_BYTES);
    assert(broot != NULL);
    bool bval = false;
    assert(json_util_get_bool(broot, "ok", &bval) == true && bval == true);
    assert(json_util_get_bool(broot, "no", &bval) == true && bval == false);
    assert(json_util_get_bool(broot, "str", &bval) == false);
    assert(json_util_get_bool(broot, "num", &bval) == false);
    assert(json_util_get_bool(broot, "nil", &bval) == false);
    assert(json_util_get_bool(broot, "missing", &bval) == false);
    cJSON_Delete(broot);
}

static void make_valid_sample(api_weather_t *out, int64_t updated_at)
{
    memset(out, 0, sizeof(*out));
    snprintf(out->city, sizeof(out->city), "guangzhou");
    snprintf(out->city_name, sizeof(out->city_name), "广州");
    snprintf(out->condition, sizeof(out->condition), "多云");
    snprintf(out->icon, sizeof(out->icon), "04d");
    out->temp_c = 26;
    out->feels_like_c = 28;
    out->humidity_pct = 72;
    out->updated_at = updated_at;
}

static void test_3_to_9_state_machine_and_errors(void)
{
    const int64_t base_unix = 1796054400LL;
    const int64_t base_mono = 1000LL * 1000000LL;

    api_weather_t gz = {0};
    make_valid_sample(&gz, base_unix);

    /* 3. 错误城市 ID 校验 + HTTP 404/400 */
    assert(weather_city_id_is_valid("guangzhou") == true);
    assert(weather_city_id_is_valid("hong_kong-01") == true);
    assert(weather_city_id_is_valid("") == false);
    assert(weather_city_id_is_valid("guang zhou") == false);
    assert(weather_city_id_is_valid("guangzhou?x=1") == false);
    assert(weather_classify_http_result(0, 404, false, false, false) == WEATHER_FETCH_INVALID_CITY);

    /* 8. 缓存有效：正常更新后 status == OK 且 stale == false */
    weather_snapshot_t snap;
    weather_snapshot_init(&snap, "guangzhou", true);
    assert(snap.status == WEATHER_STATUS_LOADING);

    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OK, 200, &gz, base_unix + 600, base_mono);
    assert(snap.status == WEATHER_STATUS_OK);
    assert(snap.has_data == true);
    assert(snap.stale == false);
    assert(strcmp(snap.data.city_name, "广州") == 0);

    /* 4. HTTP 4xx（保留已有缓存并标记过期） */
    assert(weather_classify_http_result(0, 403, false, false, false) == WEATHER_FETCH_HTTP_4XX);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_HTTP_4XX, 403, NULL, base_unix + 700, base_mono + 100);
    assert(snap.status == WEATHER_STATUS_STALE);
    assert(snap.last_err == WEATHER_ERR_HTTP_4XX);
    assert(snap.has_data == true);
    assert(snap.data.temp_c == 26);

    /* 恢复一次有效状态 */
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OK, 200, &gz, base_unix + 800, base_mono + 200);
    assert(snap.status == WEATHER_STATUS_OK);

    /* 5. HTTP 5xx / 429（保留缓存并标记过期） */
    assert(weather_classify_http_result(0, 502, false, false, false) == WEATHER_FETCH_HTTP_5XX);
    assert(weather_classify_http_result(0, 429, false, false, false) == WEATHER_FETCH_HTTP_5XX);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_HTTP_5XX, 502, NULL, base_unix + 900, base_mono + 300);
    assert(snap.status == WEATHER_STATUS_STALE);
    assert(snap.last_err == WEATHER_ERR_HTTP_5XX);
    assert(snap.has_data == true);

    /* 7. HTTPS 证书校验错误（保留缓存，报错类型为 WEATHER_ERR_TLS） */
    assert(weather_classify_http_result(-1, 0, false, true, false) == WEATHER_FETCH_TLS);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_TLS, 0, NULL, base_unix + 1000, base_mono + 400);
    assert(snap.status == WEATHER_STATUS_STALE);
    assert(snap.last_err == WEATHER_ERR_TLS);
    assert(snap.has_data == true);

    /* 6. Wi-Fi 断开（status == OFFLINE 且保留缓存） */
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OFFLINE, 0, NULL, base_unix + 1100, base_mono + 500);
    assert(snap.status == WEATHER_STATUS_OFFLINE);
    assert(snap.offline == true);
    assert(snap.has_data == true);
    assert(strcmp(snap.data.condition, "多云") == 0);

    /* 无缓存遇错 -> status == ERROR */
    weather_snapshot_t empty_snap;
    weather_snapshot_init(&empty_snap, "guangzhou", true);
    weather_snapshot_apply_fetch(&empty_snap, WEATHER_FETCH_TLS, 0, NULL, base_unix, base_mono);
    assert(empty_snap.status == WEATHER_STATUS_ERROR);
    assert(empty_snap.has_data == false);

    /* 未配置网关 -> status == WEATHER_STATUS_UNCONFIGURED */
    weather_snapshot_t uncfg_snap;
    weather_snapshot_init(&uncfg_snap, "guangzhou", false);
    assert(uncfg_snap.status == WEATHER_STATUS_UNCONFIGURED);
    assert(uncfg_snap.last_err == WEATHER_ERR_UNCONFIGURED);

    /* 切换城市初始化应清空旧城市缓存 */
    weather_snapshot_init(&snap, "shenzhen", true);
    assert(snap.has_data == false);
    assert(strcmp(snap.city_id, "shenzhen") == 0);
    assert(snap.status == WEATHER_STATUS_LOADING);

    /* 9. 缓存过期（超过 WEATHER_STALE_AGE_SEC = 5400s） */
    weather_snapshot_init(&snap, "guangzhou", true);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OK, 200, &gz, base_unix + 100, base_mono);
    assert(snap.stale == false);
    weather_snapshot_refresh_derived(&snap, true, base_unix + WEATHER_STALE_AGE_SEC + 1LL, base_mono + 1000LL);
    assert(snap.stale == true);
    assert(snap.status == WEATHER_STATUS_STALE);
    assert(snap.has_data == true);

    /* 单调时钟在未校时（now_unix == 0）时同样能判定缓存过期 */
    weather_snapshot_init(&snap, "guangzhou", true);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OK, 200, &gz, 0, base_mono);
    assert(snap.stale == false);
    weather_snapshot_refresh_derived(&snap, true, 0,
                                     base_mono + ((int64_t)WEATHER_STALE_AGE_SEC + 5LL) * 1000000LL);
    assert(snap.stale == true);
    assert(snap.status == WEATHER_STATUS_STALE);
}

static void test_10_rtc_reboot_recovery(void)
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

    /* integrity_ok == false 必须拒绝恢复 */
    assert(time_sync_validate_rtc_tm(&valid_tm, false, &epoch) == false);

    /* 2 月 31 日非法日期必须拒绝 */
    struct tm bad_tm = valid_tm;
    bad_tm.tm_mon = 1;
    bad_tm.tm_mday = 31;
    assert(time_sync_validate_rtc_tm(&bad_tm, true, &epoch) == false);
}

static void test_11_v11_weather_schema_and_backoff(void)
{
    const char *v11_json =
        "{"
        "  \"city\": \"guangzhou\","
        "  \"city_name\": \"广州\","
        "  \"temperature_c\": 25,"
        "  \"condition_code\": \"02d\","
        "  \"condition_text_zh\": \"少云\","
        "  \"temp_max_c\": 28,"
        "  \"temp_min_c\": 19,"
        "  \"observed_at\": 1796106300,"
        "  \"forecast_date\": \"2026-12-01\","
        "  \"updated_at\": 1796106600,"
        "  \"source\": \"QWeather\","
        "  \"is_stale\": true,"
        "  \"data_status\": \"stale\""
        "}";
    api_weather_t w = {0};
    assert(weather_parse_json(v11_json, strlen(v11_json), &w) == true);
    assert(w.temp_c == 25);
    assert(w.has_range && w.temp_max_c == 28 && w.temp_min_c == 19);
    assert(strcmp(w.condition, "少云") == 0);
    assert(strcmp(w.icon, "02d") == 0);
    assert(strcmp(w.source, "QWeather") == 0);
    assert(strcmp(w.forecast_date, "2026-12-01") == 0);
    assert(w.observed_at == 1796106300LL);
    assert(w.is_stale == true);

    weather_snapshot_t snap;
    weather_snapshot_init(&snap, "guangzhou", true);
    weather_snapshot_apply_fetch(&snap, WEATHER_FETCH_OK, 200, &w, 1796106605LL, 1000LL);
    assert(snap.status == WEATHER_CACHED && snap.stale == true);

    assert(weather_theme_from_icon("100") == WEATHER_THEME_SUNNY);
    assert(weather_theme_from_icon("150") == WEATHER_THEME_NIGHT);
    assert(weather_theme_from_icon("302") == WEATHER_THEME_THUNDER);
    assert(weather_theme_from_icon("401") == WEATHER_THEME_SNOWY);

    assert(weather_backoff_delay_sec(1) == 30U);
    assert(weather_backoff_delay_sec(3) == 120U);
    assert(weather_backoff_delay_sec(5) == 600U);
}

int main(void)
{
    test_1_normal_weather_json();
    test_2_missing_null_type_overflow_utf8_oversize();
    test_3_to_9_state_machine_and_errors();
    test_10_rtc_reboot_recovery();
    test_11_v11_weather_schema_and_backoff();

    printf("test_weather_and_rtc: ALL 11 SCENARIOS PASSED\n");
    return 0;
}
