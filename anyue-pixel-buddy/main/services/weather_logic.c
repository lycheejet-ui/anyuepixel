/*
 * ShowAPI 天气预报国际版（3540-1）纯 C 业务逻辑实现
 */

#include "weather_logic.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "json_util.h"
#include "zlib.h"

#define SHOWAPI_NVS_MAGIC       0x53485754U /* "SHWT" */
#define SHOWAPI_TEMP_MIN_C      (-90.0)
#define SHOWAPI_TEMP_MAX_C      (70.0)
#define SHOWAPI_PM25_MIN        0.0
#define SHOWAPI_PM25_MAX        2000.0
#define WEATHER_CST_OFFSET_SEC  (8LL * 3600LL)

static bool get_finite_number(const cJSON *obj, const char *key, double *out)
{
    if (obj == NULL || key == NULL || out == NULL) {
        return false;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    double v = item->valuedouble;
    if (!isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

static bool str_contains_ci(const char *hay, const char *needle)
{
    if (hay == NULL || needle == NULL || needle[0] == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; p++) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

bool weather_city_id_is_valid(const char *city_id)
{
    if (city_id == NULL) {
        return false;
    }
    size_t len = strnlen(city_id, 32U);
    if (len == 0U || len >= 32U) {
        return false;
    }
    for (size_t i = 0U; i < len; i++) {
        char c = city_id[i];
        bool ok = (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') ||
                  (c == '_') || (c == '-');
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool showapi_validate_data(const showapi_weather_data_t *d, const char *expected_city_id)
{
    if (d == NULL || !weather_city_id_is_valid(d->city_id)) {
        return false;
    }
    if (expected_city_id != NULL && strcmp(d->city_id, expected_city_id) != 0) {
        return false;
    }
    size_t wlen = strnlen(d->weather_text, sizeof(d->weather_text));
    if (wlen == 0U || wlen >= sizeof(d->weather_text) ||
        !json_util_is_valid_utf8(d->weather_text, wlen)) {
        return false;
    }
    if (!isfinite(d->temp_c_raw) ||
        d->temp_c_raw < SHOWAPI_TEMP_MIN_C ||
        d->temp_c_raw > SHOWAPI_TEMP_MAX_C) {
        return false;
    }
    if (d->humidity_pct > 100U) {
        return false;
    }
    if (d->has_pm25) {
        if (!isfinite(d->pm25_raw) ||
            d->pm25_raw < SHOWAPI_PM25_MIN ||
            d->pm25_raw > SHOWAPI_PM25_MAX ||
            d->pm25_display < 0 ||
            d->pm25_display > 2000) {
            return false;
        }
    } else if (d->pm25_display != -1) {
        return false;
    }
    return true;
}

static bool is_quota_error_hint(int res_code, const char *err_msg, int ret_code, const char *remark)
{
    if (res_code == -2 || res_code == -3 || res_code == 429 || ret_code == -2) {
        return true;
    }
    if (err_msg != NULL &&
        (strstr(err_msg, "次数") != NULL || strstr(err_msg, "配额") != NULL ||
         strstr(err_msg, "余额") != NULL || str_contains_ci(err_msg, "quota") ||
         str_contains_ci(err_msg, "limit"))) {
        return true;
    }
    if (remark != NULL &&
        (strstr(remark, "次数") != NULL || strstr(remark, "配额") != NULL ||
         str_contains_ci(remark, "quota") || str_contains_ci(remark, "limit"))) {
        return true;
    }
    return false;
}

static void parse_optional_string(const cJSON *obj, const char *key, char *out, size_t cap)
{
    out[0] = '\0';
    if (obj == NULL || key == NULL) {
        return;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        return;
    }
    size_t len = strlen(item->valuestring);
    if (len > 0U && len < cap && json_util_is_valid_utf8(item->valuestring, len)) {
        memcpy(out, item->valuestring, len + 1U);
    }
}

showapi_parse_result_t showapi_parse_current_json(const char *body,
                                                  size_t body_len,
                                                  const char *city_id,
                                                  showapi_weather_data_t *out,
                                                  int *out_res_code,
                                                  int *out_ret_code)
{
    if (out_res_code != NULL) {
        *out_res_code = -1;
    }
    if (out_ret_code != NULL) {
        *out_ret_code = -1;
    }
    if (out == NULL || !weather_city_id_is_valid(city_id)) {
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }

    cJSON *root = json_util_parse_object(body, body_len, SHOWAPI_MAX_JSON_BYTES);
    if (root == NULL) {
        return SHOWAPI_PARSE_INVALID_JSON;
    }

    int64_t res_code = -1;
    if (!json_util_get_int64(root, "showapi_res_code", -1000000LL, 1000000LL, &res_code)) {
        cJSON_Delete(root);
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }
    if (out_res_code != NULL) {
        *out_res_code = (int)res_code;
    }

    char res_err_str[128] = {0};
    parse_optional_string(root, "showapi_res_error", res_err_str, sizeof(res_err_str));

    if (res_code != 0) {
        bool quota = is_quota_error_hint((int)res_code, res_err_str, 0, NULL);
        cJSON_Delete(root);
        return quota ? SHOWAPI_PARSE_QUOTA_ERROR : SHOWAPI_PARSE_API_ERROR;
    }

    const cJSON *res_body = cJSON_GetObjectItemCaseSensitive(root, "showapi_res_body");
    if (!cJSON_IsObject(res_body)) {
        cJSON_Delete(root);
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }

    int64_t ret_code = -1;
    if (!json_util_get_int64(res_body, "ret_code", -1000000LL, 1000000LL, &ret_code)) {
        cJSON_Delete(root);
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }
    if (out_ret_code != NULL) {
        *out_ret_code = (int)ret_code;
    }

    char remark[128] = {0};
    parse_optional_string(res_body, "remark", remark, sizeof(remark));

    if (ret_code != 0) {
        bool quota = is_quota_error_hint((int)res_code, res_err_str, (int)ret_code, remark);
        cJSON_Delete(root);
        return quota ? SHOWAPI_PARSE_QUOTA_ERROR : SHOWAPI_PARSE_API_ERROR;
    }

    const cJSON *now = cJSON_GetObjectItemCaseSensitive(res_body, "now");
    if (!cJSON_IsObject(now)) {
        cJSON_Delete(root);
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }

    showapi_weather_data_t parsed = {0};
    snprintf(parsed.city_id, sizeof(parsed.city_id), "%s", city_id);
    parsed.has_pm25 = false;
    parsed.pm25_raw = -1.0;
    parsed.pm25_display = -1;

    double temp_val = 0.0;
    double hum_val = 0.0;

    bool ok = json_util_get_string(now, "weather", parsed.weather_text, sizeof(parsed.weather_text), false) &&
              get_finite_number(now, "temperature", &temp_val) &&
              temp_val >= SHOWAPI_TEMP_MIN_C && temp_val <= SHOWAPI_TEMP_MAX_C &&
              get_finite_number(now, "humidity", &hum_val) &&
              hum_val >= 0.0 && hum_val <= 100.0;

    if (!ok) {
        cJSON_Delete(root);
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }

    parsed.temp_c_raw = temp_val;
    parsed.temp_c_display = (int16_t)lround(temp_val);
    parsed.humidity_pct = (uint8_t)lround(hum_val);

    /* now.air_quality 与 now.air_quality.pm2_5 允许缺失或为 null；若给出数值则必须合法 */
    const cJSON *aq = cJSON_GetObjectItemCaseSensitive(now, "air_quality");
    if (aq != NULL && !cJSON_IsNull(aq)) {
        if (!cJSON_IsObject(aq)) {
            cJSON_Delete(root);
            return SHOWAPI_PARSE_INVALID_PAYLOAD;
        }
        const cJSON *pm25_item = cJSON_GetObjectItemCaseSensitive(aq, "pm2_5");
        if (pm25_item != NULL && !cJSON_IsNull(pm25_item)) {
            double pm25_val = 0.0;
            if (!get_finite_number(aq, "pm2_5", &pm25_val) ||
                pm25_val < SHOWAPI_PM25_MIN || pm25_val > SHOWAPI_PM25_MAX) {
                cJSON_Delete(root);
                return SHOWAPI_PARSE_INVALID_PAYLOAD;
            }
            parsed.has_pm25 = true;
            parsed.pm25_raw = pm25_val;
            parsed.pm25_display = (int16_t)lround(pm25_val);
        }
    }

    /* 可选解析 cityInfo 用于实测与诊断记录，但不覆盖用户选定城市中文名 */
    const cJSON *city_info = cJSON_GetObjectItemCaseSensitive(res_body, "cityInfo");
    if (cJSON_IsObject(city_info)) {
        parse_optional_string(city_info, "city", parsed.provider_city, sizeof(parsed.provider_city));
        parse_optional_string(city_info, "region", parsed.provider_region, sizeof(parsed.provider_region));
        parse_optional_string(city_info, "country", parsed.provider_country, sizeof(parsed.provider_country));
        parse_optional_string(city_info, "localtime", parsed.provider_localtime, sizeof(parsed.provider_localtime));
        double plat = 0.0, plon = 0.0;
        if (get_finite_number(city_info, "latitude", &plat) &&
            get_finite_number(city_info, "longitude", &plon)) {
            parsed.provider_lat = plat;
            parsed.provider_lon = plon;
            parsed.has_provider_coords = true;
        }
    }

    cJSON_Delete(root);

    if (!showapi_validate_data(&parsed, city_id)) {
        return SHOWAPI_PARSE_INVALID_PAYLOAD;
    }

    *out = parsed;
    return SHOWAPI_PARSE_OK;
}

bool weather_format_hhmm_cst(int64_t utc_epoch, char *buf, size_t cap)
{
    if (buf == NULL || cap < 6U || utc_epoch < WEATHER_VALID_EPOCH_MIN) {
        return false;
    }
    time_t cst = (time_t)(utc_epoch + WEATHER_CST_OFFSET_SEC);
    struct tm tm_cst = {0};
    if (gmtime_r(&cst, &tm_cst) == NULL) {
        return false;
    }
    snprintf(buf, cap, "%02d:%02d", tm_cst.tm_hour, tm_cst.tm_min);
    return true;
}

uint32_t weather_compute_stagger_sec(const uint8_t mac[6])
{
    if (mac == NULL) {
        return 0U;
    }
    uint32_t hash = 2166136261U;
    for (size_t i = 0U; i < 6U; i++) {
        hash ^= mac[i];
        hash *= 16777619U;
    }
    return hash % (WEATHER_STAGGER_MAX_SEC + 1U);
}

bool showapi_bytes_look_like_gzip(const uint8_t *buf, size_t len)
{
    return (buf != NULL && len >= 2U && buf[0] == 0x1FU && buf[1] == 0x8BU);
}

bool showapi_decompress_gzip(const uint8_t *in, size_t in_len,
                             char *out_json, size_t out_cap, size_t *out_len)
{
    if (in == NULL || in_len < 10U || out_json == NULL || out_cap < 2U) {
        return false;
    }
    if (!showapi_bytes_look_like_gzip(in, in_len)) {
        return false;
    }

    z_stream strm = {0};
    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        return false;
    }

    strm.next_in = (Bytef *)in;
    strm.avail_in = (uInt)in_len;
    strm.next_out = (Bytef *)out_json;
    strm.avail_out = (uInt)(out_cap - 1U);

    int rc = inflate(&strm, Z_FINISH);
    size_t produced = (size_t)strm.total_out;
    inflateEnd(&strm);

    if (rc != Z_STREAM_END || produced == 0U || produced >= out_cap || strm.avail_in != 0U) {
        out_json[0] = '\0';
        return false;
    }

    out_json[produced] = '\0';
    if (out_len != NULL) {
        *out_len = produced;
    }
    return true;
}

weather_fetch_outcome_t weather_classify_http_result(int esp_err_val,
                                                     int http_status,
                                                     bool truncated,
                                                     bool tls_error,
                                                     bool gzip_error,
                                                     showapi_parse_result_t parse_res)
{
    if (tls_error) {
        return WEATHER_FETCH_TLS;
    }
    if (truncated) {
        return gzip_error ? WEATHER_FETCH_GZIP : WEATHER_FETCH_PARSE;
    }
    if (http_status == 429) {
        return WEATHER_FETCH_HTTP_429;
    }
    if (http_status >= 500 && http_status <= 599) {
        return WEATHER_FETCH_HTTP_5XX;
    }
    if (http_status >= 400 && http_status < 500) {
        return WEATHER_FETCH_HTTP_4XX;
    }
    if (esp_err_val != 0) {
        return WEATHER_FETCH_NETWORK;
    }
    if (http_status >= 200 && http_status < 300) {
        if (gzip_error) {
            return WEATHER_FETCH_GZIP;
        }
        switch (parse_res) {
        case SHOWAPI_PARSE_OK:              return WEATHER_FETCH_OK;
        case SHOWAPI_PARSE_QUOTA_ERROR:     return WEATHER_FETCH_QUOTA;
        case SHOWAPI_PARSE_API_ERROR:       return WEATHER_FETCH_API_CODE;
        case SHOWAPI_PARSE_INVALID_JSON:
        case SHOWAPI_PARSE_INVALID_PAYLOAD:
        default:                            return WEATHER_FETCH_PARSE;
        }
    }
    return WEATHER_FETCH_NETWORK;
}

static void record_city_success(weather_scheduler_t *sched, const char *city_id, int64_t utc_epoch)
{
    if (sched == NULL || !weather_city_id_is_valid(city_id) || utc_epoch < WEATHER_VALID_EPOCH_MIN) {
        return;
    }

    int empty_idx = -1;
    int oldest_idx = 0;
    for (int i = 0; i < (int)WEATHER_CITY_HISTORY_MAX; i++) {
        if (strcmp(sched->city_history[i].city_id, city_id) == 0) {
            sched->city_history[i].last_successful_fetch_utc = utc_epoch;
            return;
        }
        if (sched->city_history[i].city_id[0] == '\0' && empty_idx < 0) {
            empty_idx = i;
        }
        if (sched->city_history[i].last_successful_fetch_utc <
            sched->city_history[oldest_idx].last_successful_fetch_utc) {
            oldest_idx = i;
        }
    }

    int target = (empty_idx >= 0) ? empty_idx : oldest_idx;
    snprintf(sched->city_history[target].city_id,
             sizeof(sched->city_history[target].city_id), "%s", city_id);
    sched->city_history[target].last_successful_fetch_utc = utc_epoch;
}

int64_t weather_sched_get_city_last_success(const weather_scheduler_t *sched, const char *city_id)
{
    if (sched == NULL || !weather_city_id_is_valid(city_id)) {
        return 0;
    }
    for (int i = 0; i < (int)WEATHER_CITY_HISTORY_MAX; i++) {
        if (strcmp(sched->city_history[i].city_id, city_id) == 0) {
            return sched->city_history[i].last_successful_fetch_utc;
        }
    }
    return 0;
}

void weather_sched_init(weather_scheduler_t *sched,
                        const char *initial_city_id,
                        uint32_t stagger_sec,
                        int64_t restored_fetch_utc,
                        const char *restored_slot)
{
    if (sched == NULL) {
        return;
    }
    memset(sched, 0, sizeof(*sched));
    const char *cid = weather_city_id_is_valid(initial_city_id) ? initial_city_id : "guangzhou";
    snprintf(sched->current_city_id, sizeof(sched->current_city_id), "%s", cid);
    sched->stagger_sec = (stagger_sec > WEATHER_STAGGER_MAX_SEC) ? WEATHER_STAGGER_MAX_SEC : stagger_sec;

    if (restored_fetch_utc >= WEATHER_VALID_EPOCH_MIN) {
        record_city_success(sched, cid, restored_fetch_utc);
    }
    if (restored_slot != NULL && restored_slot[0] != '\0') {
        snprintf(sched->last_attempted_slot, sizeof(sched->last_attempted_slot), "%s", restored_slot);
    }
}

bool weather_sched_active_slot_cst(int64_t utc_epoch,
                                   uint32_t stagger_sec,
                                   char *out_slot,
                                   size_t cap)
{
    if (utc_epoch < WEATHER_VALID_EPOCH_MIN) {
        return false;
    }
    if (stagger_sec > WEATHER_STAGGER_MAX_SEC) {
        stagger_sec = WEATHER_STAGGER_MAX_SEC;
    }

    time_t cst = (time_t)(utc_epoch + WEATHER_CST_OFFSET_SEC);
    struct tm tm_cst = {0};
    if (gmtime_r(&cst, &tm_cst) == NULL) {
        return false;
    }

    int64_t sec_of_day = (int64_t)tm_cst.tm_hour * 3600LL +
                         (int64_t)tm_cst.tm_min * 60LL +
                         (int64_t)tm_cst.tm_sec;

    static const int k_slot_hours[4] = { 8, 12, 16, 20 };
    for (int i = 0; i < 4; i++) {
        int64_t target = (int64_t)k_slot_hours[i] * 3600LL + (int64_t)stagger_sec;
        if (sec_of_day >= target && sec_of_day < (target + 60LL)) {
            if (out_slot != NULL && cap >= 12U) {
                snprintf(out_slot, cap, "%04d%02d%02d-%02d",
                         tm_cst.tm_year + 1900, tm_cst.tm_mon + 1, tm_cst.tm_mday,
                         k_slot_hours[i]);
            }
            return true;
        }
    }
    return false;
}

static bool in_coalesce_window(const weather_scheduler_t *sched, int64_t mono_now_us)
{
    return (sched->last_fetch_start_mono_us > 0) &&
           (mono_now_us >= sched->last_fetch_start_mono_us) &&
           ((mono_now_us - sched->last_fetch_start_mono_us) < WEATHER_COALESCE_WINDOW_US);
}

static bool city_needs_reconnect_refresh(const weather_scheduler_t *sched,
                                         bool time_valid,
                                         int64_t utc_now)
{
    int64_t last_ok = weather_sched_get_city_last_success(sched, sched->current_city_id);
    if (last_ok < WEATHER_VALID_EPOCH_MIN) {
        return true;
    }
    if (!time_valid || utc_now < WEATHER_VALID_EPOCH_MIN) {
        /* 已有本城市历史时间戳但系统时间未校准时，保守等待校时再判是否 > 4h */
        return false;
    }
    int64_t elapsed = utc_now - last_ok;
    /* 严格大于 4 小时（14400s）才刷新 */
    return (elapsed > WEATHER_RECONNECT_THRESHOLD_SEC);
}

weather_trigger_kind_t weather_sched_on_reconnect(weather_scheduler_t *sched,
                                                  bool configured,
                                                  bool wifi_connected,
                                                  bool time_valid,
                                                  int64_t utc_now,
                                                  int64_t mono_now_us,
                                                  bool is_startup,
                                                  bool apply_stagger)
{
    if (sched == NULL || !configured || !wifi_connected || sched->in_flight) {
        return WEATHER_TRIG_NONE;
    }
    if (in_coalesce_window(sched, mono_now_us)) {
        return WEATHER_TRIG_NONE;
    }
    if (!city_needs_reconnect_refresh(sched, time_valid, utc_now)) {
        return WEATHER_TRIG_NONE;
    }

    if (apply_stagger && sched->stagger_sec > 0U) {
        /* 重连/启动也按设备错峰上限分散（0~120s），避免群发同时撞击路由 */
        if (!sched->pending_staggered_reconnect) {
            sched->pending_staggered_reconnect = true;
            sched->reconnect_ready_mono_us = mono_now_us + ((int64_t)sched->stagger_sec * 1000000LL);
        }
        return WEATHER_TRIG_NONE;
    }

    sched->pending_staggered_reconnect = false;
    return is_startup ? WEATHER_TRIG_STARTUP : WEATHER_TRIG_RECONNECT;
}

weather_trigger_kind_t weather_sched_on_city_change(weather_scheduler_t *sched,
                                                    const char *new_city_id,
                                                    bool configured,
                                                    bool wifi_connected,
                                                    int64_t mono_now_us)
{
    (void)mono_now_us;
    if (sched == NULL || !weather_city_id_is_valid(new_city_id)) {
        return WEATHER_TRIG_NONE;
    }
    snprintf(sched->current_city_id, sizeof(sched->current_city_id), "%s", new_city_id);
    sched->consecutive_failures = 0U;
    sched->retry_not_before_mono_us = 0;

    if (!configured || !wifi_connected) {
        sched->pending_city_refresh = false;
        return WEATHER_TRIG_NONE;
    }
    if (sched->in_flight) {
        sched->pending_city_refresh = true;
        return WEATHER_TRIG_NONE;
    }
    sched->pending_city_refresh = false;
    return WEATHER_TRIG_CITY_CHANGE;
}

weather_trigger_kind_t weather_sched_eval_tick(weather_scheduler_t *sched,
                                               bool configured,
                                               bool wifi_connected,
                                               bool time_valid,
                                               int64_t utc_now,
                                               int64_t mono_now_us,
                                               char *out_slot,
                                               size_t slot_cap)
{
    if (out_slot != NULL && slot_cap > 0U) {
        out_slot[0] = '\0';
    }
    if (sched == NULL || !configured || !wifi_connected || sched->in_flight) {
        return WEATHER_TRIG_NONE;
    }

    /* 1. 优先响应用户切城期间积压的最后一次城市请求 */
    if (sched->pending_city_refresh) {
        sched->pending_city_refresh = false;
        return WEATHER_TRIG_CITY_CHANGE;
    }

    /* 2. 错峰重连到期 */
    if (sched->pending_staggered_reconnect &&
        mono_now_us >= sched->reconnect_ready_mono_us &&
        !in_coalesce_window(sched, mono_now_us)) {
        sched->pending_staggered_reconnect = false;
        if (city_needs_reconnect_refresh(sched, time_valid, utc_now)) {
            return WEATHER_TRIG_RECONNECT;
        }
    }

    /* 3. CST 08:00 / 12:00 / 16:00 / 20:00 定时槽（带 0~120s 错峰，且每槽最多 1 次） */
    if (time_valid && utc_now >= WEATHER_VALID_EPOCH_MIN) {
        char slot[16] = {0};
        if (weather_sched_active_slot_cst(utc_now, sched->stagger_sec, slot, sizeof(slot))) {
            if (strcmp(sched->last_attempted_slot, slot) != 0 &&
                !in_coalesce_window(sched, mono_now_us)) {
                if (out_slot != NULL && slot_cap > 0U) {
                    snprintf(out_slot, slot_cap, "%s", slot);
                }
                return WEATHER_TRIG_SCHEDULED_SLOT;
            }
        }
    }

    /* 4. 有界退避重试（仅网络/5xx/429/单次配额冷却，绝不死循环） */
    if (sched->retry_not_before_mono_us > 0 &&
        mono_now_us >= sched->retry_not_before_mono_us &&
        !in_coalesce_window(sched, mono_now_us)) {
        return WEATHER_TRIG_RETRY;
    }

    return WEATHER_TRIG_NONE;
}

void weather_sched_begin_request(weather_scheduler_t *sched,
                                 const char *slot_or_null,
                                 int64_t mono_now_us)
{
    if (sched == NULL) {
        return;
    }
    sched->in_flight = true;
    sched->last_fetch_start_mono_us = mono_now_us;
    sched->retry_not_before_mono_us = 0;

    if (slot_or_null != NULL && slot_or_null[0] != '\0') {
        snprintf(sched->last_attempted_slot, sizeof(sched->last_attempted_slot), "%s", slot_or_null);
    }
}

void weather_sched_finish_request(weather_scheduler_t *sched,
                                  const char *fetched_city_id,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  uint32_t retry_after_sec,
                                  int64_t utc_now,
                                  int64_t mono_now_us)
{
    if (sched == NULL) {
        return;
    }
    sched->in_flight = false;

    if (outcome == WEATHER_FETCH_OK) {
        const char *cid = weather_city_id_is_valid(fetched_city_id) ? fetched_city_id : sched->current_city_id;
        if (utc_now >= WEATHER_VALID_EPOCH_MIN) {
            record_city_success(sched, cid, utc_now);
        }
        sched->consecutive_failures = 0U;
        sched->retry_not_before_mono_us = 0;
        return;
    }

    if (outcome == WEATHER_FETCH_OFFLINE || outcome == WEATHER_FETCH_UNCONFIGURED) {
        sched->retry_not_before_mono_us = 0;
        return;
    }

    /* HTTP 400/401/403 等客户端认证错误或 ShowAPI 账户配额耗尽：不紧循环重试 */
    if (outcome == WEATHER_FETCH_HTTP_4XX || outcome == WEATHER_FETCH_QUOTA) {
        sched->retry_not_before_mono_us = 0;
        return;
    }

    if (sched->consecutive_failures < UINT8_MAX) {
        sched->consecutive_failures++;
    }
    if (sched->consecutive_failures > WEATHER_MAX_TRANSIENT_RETRIES) {
        sched->retry_not_before_mono_us = 0;
        return;
    }

    uint32_t delay_s = weather_backoff_delay_sec(sched->consecutive_failures);
    if (outcome == WEATHER_FETCH_HTTP_429 || http_status == 429) {
        uint32_t ra = (retry_after_sec > 0U) ? retry_after_sec : 60U;
        if (ra < 10U) ra = 10U;
        if (ra > 3600U) ra = 3600U;
        delay_s = ra;
    }

    sched->retry_not_before_mono_us = mono_now_us + ((int64_t)delay_s * 1000000LL);
}

uint32_t weather_backoff_delay_sec(uint8_t consecutive_failures)
{
    static const uint32_t k_schedule[] = { 30U, 60U, 120U, 300U };
    size_t idx = (consecutive_failures == 0U) ? 0U : (size_t)(consecutive_failures - 1U);
    if (idx >= (sizeof(k_schedule) / sizeof(k_schedule[0]))) {
        idx = (sizeof(k_schedule) / sizeof(k_schedule[0])) - 1U;
    }
    return k_schedule[idx];
}

bool showapi_nvs_encode(const showapi_weather_data_t *data,
                        int64_t last_successful_fetch_utc,
                        const char *last_attempted_slot,
                        showapi_nvs_blob_t *out_blob)
{
    if (out_blob == NULL || !showapi_validate_data(data, NULL)) {
        return false;
    }
    if (last_successful_fetch_utc > 0 && last_successful_fetch_utc < WEATHER_VALID_EPOCH_MIN) {
        return false;
    }

    memset(out_blob, 0, sizeof(*out_blob));
    out_blob->magic = SHOWAPI_NVS_MAGIC;
    out_blob->schema_version = SHOWAPI_CACHE_SCHEMA_VERSION;
    snprintf(out_blob->city_id, sizeof(out_blob->city_id), "%s", data->city_id);
    out_blob->last_successful_fetch_utc = last_successful_fetch_utc;
    if (last_attempted_slot != NULL && last_attempted_slot[0] != '\0') {
        snprintf(out_blob->last_attempted_slot, sizeof(out_blob->last_attempted_slot),
                 "%s", last_attempted_slot);
    }
    out_blob->data = *data;
    out_blob->crc32 = crc32_ieee((const uint8_t *)out_blob,
                                 offsetof(showapi_nvs_blob_t, crc32));
    return true;
}

bool showapi_nvs_decode(const showapi_nvs_blob_t *blob,
                        size_t blob_len,
                        const char *expected_city_id,
                        showapi_weather_data_t *out_data,
                        int64_t *out_fetch_utc,
                        char *out_slot,
                        size_t out_slot_cap)
{
    if (blob == NULL || blob_len != sizeof(showapi_nvs_blob_t) || out_data == NULL) {
        return false;
    }
    if (blob->magic != SHOWAPI_NVS_MAGIC ||
        blob->schema_version != SHOWAPI_CACHE_SCHEMA_VERSION) {
        return false;
    }

    uint32_t expected_crc = crc32_ieee((const uint8_t *)blob,
                                       offsetof(showapi_nvs_blob_t, crc32));
    if (blob->crc32 != expected_crc) {
        return false;
    }
    if (!showapi_validate_data(&blob->data, blob->city_id)) {
        return false;
    }
    /* 严防把其他城市的缓存当作当前选中城市天气展示 */
    if (expected_city_id != NULL && strcmp(blob->city_id, expected_city_id) != 0) {
        return false;
    }

    *out_data = blob->data;
    if (out_fetch_utc != NULL) {
        *out_fetch_utc = blob->last_successful_fetch_utc;
    }
    if (out_slot != NULL && out_slot_cap > 0U) {
        snprintf(out_slot, out_slot_cap, "%.*s",
                 (int)(sizeof(blob->last_attempted_slot) - 1U),
                 blob->last_attempted_slot);
    }
    return true;
}

static weather_err_t outcome_to_err(weather_fetch_outcome_t outcome)
{
    switch (outcome) {
    case WEATHER_FETCH_OK:           return WEATHER_ERR_NONE;
    case WEATHER_FETCH_UNCONFIGURED: return WEATHER_ERR_UNCONFIGURED;
    case WEATHER_FETCH_OFFLINE:      return WEATHER_ERR_OFFLINE;
    case WEATHER_FETCH_HTTP_429:     return WEATHER_ERR_HTTP_429;
    case WEATHER_FETCH_HTTP_4XX:     return WEATHER_ERR_HTTP_4XX;
    case WEATHER_FETCH_HTTP_5XX:     return WEATHER_ERR_HTTP_5XX;
    case WEATHER_FETCH_QUOTA:        return WEATHER_ERR_QUOTA;
    case WEATHER_FETCH_API_CODE:     return WEATHER_ERR_API_CODE;
    case WEATHER_FETCH_TLS:          return WEATHER_ERR_TLS;
    case WEATHER_FETCH_NETWORK:      return WEATHER_ERR_NETWORK;
    case WEATHER_FETCH_GZIP:         return WEATHER_ERR_GZIP;
    case WEATHER_FETCH_PARSE:        return WEATHER_ERR_PARSE;
    default:                         return WEATHER_ERR_NETWORK;
    }
}

static bool is_snapshot_stale(const weather_snapshot_t *snap,
                              int64_t now_utc,
                              int64_t now_mono_us)
{
    if (!snap->has_data) {
        return false;
    }
    if (snap->last_err != WEATHER_ERR_NONE && snap->last_err != WEATHER_ERR_OFFLINE) {
        return true;
    }
    if (snap->last_successful_fetch_utc >= WEATHER_VALID_EPOCH_MIN &&
        now_utc >= WEATHER_VALID_EPOCH_MIN) {
        return (now_utc - snap->last_successful_fetch_utc) > WEATHER_STALE_AGE_SEC;
    }
    if (snap->last_successful_fetch_mono_us > 0 &&
        now_mono_us > snap->last_successful_fetch_mono_us) {
        return (now_mono_us - snap->last_successful_fetch_mono_us) >
               (WEATHER_STALE_AGE_SEC * 1000000LL);
    }
    /* 未有有效时间参照的重启恢复缓存，必须标为陈旧，不冒充实时数据 */
    return true;
}

void weather_snapshot_init(weather_snapshot_t *snap, const char *city_id, bool configured)
{
    if (snap == NULL) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    snap->configured = configured;
    const char *cid = weather_city_id_is_valid(city_id) ? city_id : "guangzhou";
    snprintf(snap->selected_city_id, sizeof(snap->selected_city_id), "%s", cid);
    snap->status = configured ? WEATHER_STATE_OFFLINE_NO_DATA : WEATHER_STATE_NOT_CONFIGURED;
    snap->last_err = configured ? WEATHER_ERR_NONE : WEATHER_ERR_UNCONFIGURED;
}

bool weather_snapshot_switch_city(weather_snapshot_t *snap,
                                  const char *new_city_id,
                                  const showapi_weather_data_t *cached_or_null,
                                  int64_t cached_fetch_utc)
{
    if (snap == NULL || !weather_city_id_is_valid(new_city_id)) {
        return false;
    }
    snprintf(snap->selected_city_id, sizeof(snap->selected_city_id), "%s", new_city_id);
    snap->last_err = WEATHER_ERR_NONE;
    snap->last_http_status = 0;

    if (cached_or_null != NULL && showapi_validate_data(cached_or_null, new_city_id)) {
        snap->data = *cached_or_null;
        snap->has_data = true;
        snap->last_successful_fetch_utc = cached_fetch_utc;
        snap->last_successful_fetch_mono_us = 0;
        snap->stale = true;
        snap->status = WEATHER_STATE_STALE;
        return true;
    }

    memset(&snap->data, 0, sizeof(snap->data));
    snap->has_data = false;
    snap->last_successful_fetch_utc = 0;
    snap->last_successful_fetch_mono_us = 0;
    snap->stale = false;
    snap->status = snap->configured ? WEATHER_STATE_CONNECTING : WEATHER_STATE_NOT_CONFIGURED;
    return false;
}

void weather_snapshot_restore_cached(weather_snapshot_t *snap,
                                     const showapi_weather_data_t *data,
                                     int64_t last_successful_fetch_utc)
{
    if (snap == NULL || !showapi_validate_data(data, snap->selected_city_id)) {
        return;
    }
    snap->data = *data;
    snap->has_data = true;
    snap->last_successful_fetch_utc = last_successful_fetch_utc;
    snap->last_successful_fetch_mono_us = 0;
    snap->stale = true;
    if (snap->configured) {
        snap->status = WEATHER_STATE_STALE;
    }
}

void weather_snapshot_set_connecting(weather_snapshot_t *snap, bool connecting)
{
    if (snap == NULL) {
        return;
    }
    snap->connecting = connecting;
    if (connecting && snap->configured && !snap->has_data) {
        snap->status = WEATHER_STATE_CONNECTING;
    }
}

void weather_snapshot_apply_fetch(weather_snapshot_t *snap,
                                  const char *requested_city_id,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  const showapi_weather_data_t *parsed_data,
                                  int64_t now_utc,
                                  int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }
    snap->connecting = false;

    /* 丢弃已过时（在用户切换城市前发起）的在途响应 */
    if (requested_city_id != NULL &&
        strcmp(snap->selected_city_id, requested_city_id) != 0) {
        return;
    }

    snap->last_http_status = http_status;

    if (outcome == WEATHER_FETCH_OK && parsed_data != NULL &&
        showapi_validate_data(parsed_data, snap->selected_city_id)) {
        snap->data = *parsed_data;
        snap->has_data = true;
        snap->last_successful_fetch_utc = (now_utc >= WEATHER_VALID_EPOCH_MIN) ? now_utc : 0;
        snap->last_successful_fetch_mono_us = now_mono_us;
        snap->last_err = WEATHER_ERR_NONE;
        snap->offline = false;
        snap->stale = false;
        snap->status = WEATHER_STATE_FRESH;
        return;
    }

    snap->last_err = outcome_to_err(outcome);

    if (outcome == WEATHER_FETCH_UNCONFIGURED) {
        snap->configured = false;
        snap->offline = false;
        snap->status = WEATHER_STATE_NOT_CONFIGURED;
        return;
    }

    if (outcome == WEATHER_FETCH_OFFLINE) {
        snap->offline = true;
        if (snap->has_data) {
            snap->stale = is_snapshot_stale(snap, now_utc, now_mono_us);
            snap->status = WEATHER_STATE_OFFLINE_CACHED;
        } else {
            snap->status = WEATHER_STATE_OFFLINE_NO_DATA;
        }
        return;
    }

    /* API / 网络 / 429 / 配额报错：绝对保留既有有效缓存 */
    snap->offline = false;
    if (snap->has_data) {
        snap->stale = true;
        snap->status = WEATHER_STATE_STALE;
    } else {
        snap->stale = false;
        snap->status = WEATHER_STATE_ERROR;
    }
}

void weather_snapshot_refresh_derived(weather_snapshot_t *snap,
                                      bool wifi_connected,
                                      bool time_valid,
                                      int64_t now_utc,
                                      int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }
    snap->wifi_connected = wifi_connected;
    snap->time_valid = time_valid;
    snap->offline = !wifi_connected;

    if (!snap->configured) {
        snap->status = WEATHER_STATE_NOT_CONFIGURED;
        return;
    }

    if (snap->has_data) {
        snap->stale = is_snapshot_stale(snap, now_utc, now_mono_us);
        if (!wifi_connected) {
            snap->status = WEATHER_STATE_OFFLINE_CACHED;
        } else if (snap->stale) {
            snap->status = WEATHER_STATE_STALE;
        } else {
            snap->status = WEATHER_STATE_FRESH;
        }
        return;
    }

    if (!wifi_connected) {
        snap->status = WEATHER_STATE_OFFLINE_NO_DATA;
        return;
    }
    if (snap->connecting) {
        snap->status = WEATHER_STATE_CONNECTING;
        return;
    }
    if (snap->last_err != WEATHER_ERR_NONE && snap->last_err != WEATHER_ERR_OFFLINE) {
        snap->status = WEATHER_STATE_ERROR;
    } else {
        snap->status = WEATHER_STATE_CONNECTING;
    }
}

weather_theme_id_t weather_theme_from_description(const char *w)
{
    if (w == NULL || w[0] == '\0') {
        return WEATHER_THEME_CLOUDY;
    }
    if (strstr(w, "雷") != NULL || str_contains_ci(w, "thunder") || str_contains_ci(w, "storm")) {
        return WEATHER_THEME_THUNDER;
    }
    if (strstr(w, "雪") != NULL || strstr(w, "冰") != NULL ||
        str_contains_ci(w, "snow") || str_contains_ci(w, "sleet")) {
        return WEATHER_THEME_SNOWY;
    }
    if (strstr(w, "雨") != NULL || str_contains_ci(w, "rain") ||
        str_contains_ci(w, "drizzle") || str_contains_ci(w, "shower")) {
        return WEATHER_THEME_RAINY;
    }
    if (strstr(w, "阴") != NULL || strstr(w, "雾") != NULL || strstr(w, "霾") != NULL ||
        str_contains_ci(w, "overcast") || str_contains_ci(w, "fog") ||
        str_contains_ci(w, "mist") || str_contains_ci(w, "haze")) {
        return WEATHER_THEME_OVERCAST;
    }
    if (strstr(w, "云") != NULL || str_contains_ci(w, "cloud")) {
        return WEATHER_THEME_CLOUDY;
    }
    if (strstr(w, "晴") != NULL || str_contains_ci(w, "clear") || str_contains_ci(w, "sunny")) {
        return WEATHER_THEME_SUNNY;
    }
    return WEATHER_THEME_CLOUDY;
}

weather_theme_id_t weather_theme_from_icon(const char *icon)
{
    if (icon == NULL || icon[0] == '\0') {
        return WEATHER_THEME_CLOUDY;
    }

    size_t len = strlen(icon);
    if (len >= 3U && icon[len - 1U] == 'n') {
        return WEATHER_THEME_NIGHT;
    }

    if (strncmp(icon, "01", 2) == 0 || strcmp(icon, "100") == 0) {
        return WEATHER_THEME_SUNNY;
    }
    if (strcmp(icon, "150") == 0 || strcmp(icon, "151") == 0 ||
        strcmp(icon, "152") == 0 || strcmp(icon, "153") == 0) {
        return WEATHER_THEME_NIGHT;
    }
    if (strncmp(icon, "02", 2) == 0 || strncmp(icon, "03", 2) == 0 ||
        strcmp(icon, "101") == 0 || strcmp(icon, "102") == 0 || strcmp(icon, "103") == 0) {
        return WEATHER_THEME_CLOUDY;
    }
    if (strncmp(icon, "04", 2) == 0 || strncmp(icon, "50", 2) == 0 ||
        strcmp(icon, "104") == 0 || (icon[0] == '5' && len == 3U)) {
        return WEATHER_THEME_OVERCAST;
    }
    if (strncmp(icon, "11", 2) == 0 ||
        strcmp(icon, "302") == 0 || strcmp(icon, "303") == 0 || strcmp(icon, "304") == 0) {
        return WEATHER_THEME_THUNDER;
    }
    if (strncmp(icon, "09", 2) == 0 || strncmp(icon, "10", 2) == 0 ||
        (icon[0] == '3' && len == 3U)) {
        return WEATHER_THEME_RAINY;
    }
    if (strncmp(icon, "13", 2) == 0 || (icon[0] == '4' && len == 3U)) {
        return WEATHER_THEME_SNOWY;
    }
    return WEATHER_THEME_CLOUDY;
}
