/*
 * 天气业务逻辑实现（纯 C，无平台依赖）
 */

#include "weather_logic.h"

#include <stdio.h>
#include <string.h>

#include "json_util.h"

#define WEATHER_TEMP_MIN_C          (-90)
#define WEATHER_TEMP_MAX_C          70
#define WEATHER_FEELS_MIN_C         (-100)
#define WEATHER_FEELS_MAX_C         80

bool weather_city_id_is_valid(const char *city_id)
{
    if (city_id == NULL) {
        return false;
    }
    size_t len = strnlen(city_id, API_CITY_MAX);
    if (len == 0U || len >= API_CITY_MAX) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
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

bool weather_parse_json(const char *body, size_t body_len, api_weather_t *out)
{
    if (out == NULL) {
        return false;
    }

    cJSON *root = json_util_parse_object(body, body_len, WEATHER_MAX_BODY_BYTES);
    if (root == NULL) {
        return false;
    }

    api_weather_t parsed = {0};
    int64_t temp_c = 0;
    int64_t feels_c = 0;
    int64_t humidity = 0;
    int64_t updated_at = 0;

    bool ok = json_util_get_string(root, "city", parsed.city, sizeof(parsed.city), false) &&
              json_util_get_string(root, "city_name", parsed.city_name, sizeof(parsed.city_name), false) &&
              json_util_get_string(root, "condition", parsed.condition, sizeof(parsed.condition), false) &&
              json_util_get_string(root, "icon", parsed.icon, sizeof(parsed.icon), false) &&
              json_util_get_int64(root, "temp_c", WEATHER_TEMP_MIN_C, WEATHER_TEMP_MAX_C, &temp_c) &&
              json_util_get_int64(root, "feels_like_c", WEATHER_FEELS_MIN_C, WEATHER_FEELS_MAX_C, &feels_c) &&
              json_util_get_int64(root, "humidity_pct", 0, 100, &humidity) &&
              json_util_get_int64(root, "updated_at", WEATHER_VALID_EPOCH_MIN, WEATHER_VALID_EPOCH_MAX, &updated_at);

    if (ok) {
        const cJSON *max_item = cJSON_GetObjectItemCaseSensitive(root, "temp_max_c");
        const cJSON *min_item = cJSON_GetObjectItemCaseSensitive(root, "temp_min_c");
        if (max_item != NULL || min_item != NULL) {
            int64_t t_max = 0;
            int64_t t_min = 0;
            if (max_item == NULL || min_item == NULL ||
                !json_util_get_int64(root, "temp_max_c", WEATHER_TEMP_MIN_C, WEATHER_TEMP_MAX_C, &t_max) ||
                !json_util_get_int64(root, "temp_min_c", WEATHER_TEMP_MIN_C, WEATHER_TEMP_MAX_C, &t_min) ||
                t_max < t_min) {
                ok = false;
            } else {
                parsed.temp_max_c = (int16_t)t_max;
                parsed.temp_min_c = (int16_t)t_min;
                parsed.has_range = true;
            }
        }
    }

    cJSON_Delete(root);

    if (!ok) {
        return false;
    }

    parsed.temp_c = (int16_t)temp_c;
    parsed.feels_like_c = (int16_t)feels_c;
    parsed.humidity_pct = (uint8_t)humidity;
    parsed.updated_at = updated_at;

    *out = parsed;
    return true;
}

bool weather_cache_is_stale(int64_t updated_at_unix, int64_t now_unix, int64_t max_age_sec)
{
    if (updated_at_unix < WEATHER_VALID_EPOCH_MIN) {
        return true;
    }
    if (now_unix < WEATHER_VALID_EPOCH_MIN) {
        return false;
    }
    return (now_unix - updated_at_unix) > max_age_sec;
}

void weather_snapshot_init(weather_snapshot_t *snap, const char *city_id, bool configured)
{
    if (snap == NULL) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    if (weather_city_id_is_valid(city_id)) {
        snprintf(snap->city_id, sizeof(snap->city_id), "%s", city_id);
    } else {
        snprintf(snap->city_id, sizeof(snap->city_id), "%s", "guangzhou");
    }
    snap->status = configured ? WEATHER_STATUS_LOADING : WEATHER_STATUS_UNCONFIGURED;
    snap->last_err = configured ? WEATHER_ERR_NONE : WEATHER_ERR_UNCONFIGURED;
}

static weather_err_t outcome_to_err(weather_fetch_outcome_t outcome)
{
    switch (outcome) {
    case WEATHER_FETCH_OK:           return WEATHER_ERR_NONE;
    case WEATHER_FETCH_UNCONFIGURED: return WEATHER_ERR_UNCONFIGURED;
    case WEATHER_FETCH_OFFLINE:      return WEATHER_ERR_OFFLINE;
    case WEATHER_FETCH_INVALID_CITY: return WEATHER_ERR_INVALID_CITY;
    case WEATHER_FETCH_HTTP_4XX:     return WEATHER_ERR_HTTP_4XX;
    case WEATHER_FETCH_HTTP_5XX:     return WEATHER_ERR_HTTP_5XX;
    case WEATHER_FETCH_TLS:          return WEATHER_ERR_TLS;
    case WEATHER_FETCH_NETWORK:      return WEATHER_ERR_NETWORK;
    case WEATHER_FETCH_PARSE:        return WEATHER_ERR_PARSE;
    default:                         return WEATHER_ERR_NETWORK;
    }
}

void weather_snapshot_apply_fetch(weather_snapshot_t *snap,
                                  weather_fetch_outcome_t outcome,
                                  int http_status,
                                  const api_weather_t *parsed_data,
                                  int64_t now_unix,
                                  int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }

    snap->last_http_status = http_status;

    if (outcome == WEATHER_FETCH_OK && parsed_data != NULL) {
        snap->data = *parsed_data;
        snap->has_data = true;
        snap->fetched_at_unix = (now_unix >= WEATHER_VALID_EPOCH_MIN) ? now_unix : 0;
        snap->fetched_at_mono_us = now_mono_us;
        snap->last_err = WEATHER_ERR_NONE;
        snap->offline = false;
        snap->stale = weather_cache_is_stale(parsed_data->updated_at, now_unix, WEATHER_STALE_AGE_SEC);
        snap->status = snap->stale ? WEATHER_STATUS_STALE : WEATHER_STATUS_OK;
        return;
    }

    snap->last_err = outcome_to_err(outcome);

    if (outcome == WEATHER_FETCH_UNCONFIGURED) {
        snap->offline = false;
        snap->status = WEATHER_STATUS_UNCONFIGURED;
        return;
    }

    if (outcome == WEATHER_FETCH_OFFLINE) {
        snap->offline = true;
        if (snap->has_data) {
            snap->stale = snap->stale ||
                          weather_cache_is_stale(snap->data.updated_at, now_unix, WEATHER_STALE_AGE_SEC);
        } else {
            snap->stale = false;
        }
        snap->status = WEATHER_STATUS_OFFLINE;
        return;
    }

    /* 任何网络、TLS、4xx、5xx 或解析错误均保留已有有效缓存，并标注为过期/降级 */
    snap->offline = false;
    if (snap->has_data) {
        snap->stale = true;
        snap->status = WEATHER_STATUS_STALE;
    } else {
        snap->stale = false;
        snap->status = WEATHER_STATUS_ERROR;
    }
}

void weather_snapshot_refresh_derived(weather_snapshot_t *snap,
                                      bool wifi_connected,
                                      int64_t now_unix,
                                      int64_t now_mono_us)
{
    if (snap == NULL) {
        return;
    }

    if (snap->has_data && !snap->stale) {
        bool wall_stale = weather_cache_is_stale(snap->data.updated_at, now_unix, WEATHER_STALE_AGE_SEC);
        bool mono_stale = (now_mono_us > snap->fetched_at_mono_us) &&
                          ((now_mono_us - snap->fetched_at_mono_us) > ((int64_t)WEATHER_STALE_AGE_SEC * 1000000LL));
        if (wall_stale || mono_stale) {
            snap->stale = true;
        }
    }

    if (snap->status == WEATHER_STATUS_UNCONFIGURED) {
        return;
    }

    if (!wifi_connected) {
        snap->offline = true;
        snap->status = WEATHER_STATUS_OFFLINE;
        return;
    }

    snap->offline = false;
    if (snap->has_data) {
        snap->status = snap->stale ? WEATHER_STATUS_STALE : WEATHER_STATUS_OK;
    } else if (snap->last_err != WEATHER_ERR_NONE && snap->last_err != WEATHER_ERR_OFFLINE) {
        snap->status = WEATHER_STATUS_ERROR;
    } else {
        snap->status = WEATHER_STATUS_LOADING;
    }
}

weather_fetch_outcome_t weather_classify_http_result(int esp_err_val,
                                                     int http_status,
                                                     bool truncated,
                                                     bool tls_error,
                                                     bool parse_ok)
{
    if (truncated) {
        return WEATHER_FETCH_PARSE;
    }
    if (tls_error) {
        return WEATHER_FETCH_TLS;
    }
    if (http_status >= 200 && http_status < 300 && esp_err_val == 0) {
        return parse_ok ? WEATHER_FETCH_OK : WEATHER_FETCH_PARSE;
    }
    if (http_status == 400 || http_status == 404) {
        return WEATHER_FETCH_INVALID_CITY;
    }
    if (http_status == 429 || (http_status >= 500 && http_status <= 599)) {
        return WEATHER_FETCH_HTTP_5XX;
    }
    if (http_status >= 400 && http_status < 500) {
        return WEATHER_FETCH_HTTP_4XX;
    }
    if (esp_err_val != 0) {
        return WEATHER_FETCH_NETWORK;
    }
    return WEATHER_FETCH_PARSE;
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

    if (strncmp(icon, "01", 2) == 0) {
        return WEATHER_THEME_SUNNY;
    }
    if (strncmp(icon, "02", 2) == 0 || strncmp(icon, "03", 2) == 0) {
        return WEATHER_THEME_CLOUDY;
    }
    if (strncmp(icon, "04", 2) == 0 || strncmp(icon, "50", 2) == 0) {
        return WEATHER_THEME_OVERCAST;
    }
    if (strncmp(icon, "09", 2) == 0 || strncmp(icon, "10", 2) == 0) {
        return WEATHER_THEME_RAINY;
    }
    if (strncmp(icon, "11", 2) == 0) {
        return WEATHER_THEME_THUNDER;
    }
    if (strncmp(icon, "13", 2) == 0) {
        return WEATHER_THEME_SNOWY;
    }
    return WEATHER_THEME_CLOUDY;
}
