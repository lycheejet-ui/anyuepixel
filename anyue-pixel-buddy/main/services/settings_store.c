#include "settings_store.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "market_logic.h"
#include "weather_logic.h"

static const char *TAG = "settings_store";

#define SETTINGS_NVS_NAMESPACE  "anyue_cfg"
#define KEY_BRIGHTNESS          "brightness"
#define KEY_VOLUME              "volume"
#define KEY_MUTED               "muted"
#define KEY_TIMEOUT_SEC         "timeout_s"
#define KEY_CITY_ID             "city_id"
#define KEY_MARKET_INST         "mkt_inst"
#define KEY_VOICE_LANG          "voice_lang"
#define KEY_CLOCK_24H           "clock_24h"
#define FALLBACK_CITY_ID        "guangzhou"

static app_settings_t s_cached = {
    .brightness = SETTINGS_DEFAULT_BRIGHTNESS,
    .volume = SETTINGS_DEFAULT_VOLUME,
    .muted = SETTINGS_DEFAULT_MUTED,
    .screen_timeout_sec = SETTINGS_DEFAULT_TIMEOUT_SEC,
    .voice_lang = SETTINGS_DEFAULT_VOICE_LANG,
    .clock_24h = SETTINGS_DEFAULT_CLOCK_24H,
    .weather_city_id = FALLBACK_CITY_ID,
    .market_instrument = SETTINGS_DEFAULT_INSTRUMENT,
};
static bool s_initialized = false;
static SemaphoreHandle_t s_lock;

static uint8_t sanitize_brightness(uint8_t val)
{
    if (val < 10U) {
        return 10U;
    }
    if (val > 100U) {
        return 100U;
    }
    return val;
}

static uint8_t sanitize_volume(uint8_t val)
{
    if (val > 100U) {
        return 100U;
    }
    return val;
}

bool settings_store_is_valid_timeout(uint16_t timeout_sec)
{
    switch (timeout_sec) {
    case 30U:
    case 60U:
    case 120U:
    case 180U:
    case 300U:
    case 600U:
    case 900U:
        return true;
    default:
        return false;
    }
}

bool settings_store_is_valid_city_id(const char *city_id)
{
    return weather_city_id_is_valid(city_id);
}

static const char *default_city_id(void)
{
    return settings_store_is_valid_city_id(CONFIG_ANYUE_DEFAULT_CITY_ID)
        ? CONFIG_ANYUE_DEFAULT_CITY_ID
        : FALLBACK_CITY_ID;
}

esp_err_t settings_store_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    s_cached.brightness = SETTINGS_DEFAULT_BRIGHTNESS;
    s_cached.volume = SETTINGS_DEFAULT_VOLUME;
    s_cached.muted = SETTINGS_DEFAULT_MUTED;
    s_cached.screen_timeout_sec = SETTINGS_DEFAULT_TIMEOUT_SEC;
    s_cached.voice_lang = SETTINGS_DEFAULT_VOICE_LANG;
    s_cached.clock_24h = SETTINGS_DEFAULT_CLOCK_24H;
    snprintf(s_cached.weather_city_id, sizeof(s_cached.weather_city_id), "%s", default_city_id());
    snprintf(s_cached.market_instrument, sizeof(s_cached.market_instrument), "%s", SETTINGS_DEFAULT_INSTRUMENT);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (ret == ESP_OK) {
        uint8_t u8_val = 0;
        uint16_t u16_val = 0;
        char city_buf[SETTINGS_CITY_ID_MAX] = {0};
        size_t city_len = sizeof(city_buf);

        if (nvs_get_u8(handle, KEY_BRIGHTNESS, &u8_val) == ESP_OK) {
            s_cached.brightness = sanitize_brightness(u8_val);
        }
        if (nvs_get_u8(handle, KEY_VOLUME, &u8_val) == ESP_OK) {
            s_cached.volume = sanitize_volume(u8_val);
        }
        if (nvs_get_u8(handle, KEY_MUTED, &u8_val) == ESP_OK) {
            s_cached.muted = (u8_val != 0U);
        }
        if (nvs_get_u8(handle, KEY_VOICE_LANG, &u8_val) == ESP_OK &&
            settings_store_is_valid_voice_lang(u8_val)) {
            s_cached.voice_lang = u8_val;
        }
        if (nvs_get_u8(handle, KEY_CLOCK_24H, &u8_val) == ESP_OK) {
            s_cached.clock_24h = (u8_val != 0U);
        }
        if (nvs_get_u16(handle, KEY_TIMEOUT_SEC, &u16_val) == ESP_OK &&
            settings_store_is_valid_timeout(u16_val)) {
            s_cached.screen_timeout_sec = u16_val;
        }
        if (nvs_get_str(handle, KEY_CITY_ID, city_buf, &city_len) == ESP_OK &&
            settings_store_is_valid_city_id(city_buf)) {
            snprintf(s_cached.weather_city_id, sizeof(s_cached.weather_city_id), "%s", city_buf);
        }
        char inst_buf[SETTINGS_INSTRUMENT_MAX] = {0};
        size_t inst_len = sizeof(inst_buf);
        if (nvs_get_str(handle, KEY_MARKET_INST, inst_buf, &inst_len) == ESP_OK &&
            settings_store_is_valid_market_instrument(inst_buf)) {
            snprintf(s_cached.market_instrument, sizeof(s_cached.market_instrument), "%s", inst_buf);
        }
        nvs_close(handle);
    } else if (ret != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "打开 NVS 失败，使用默认设置: %s", esp_err_to_name(ret));
    }

    s_lock = xSemaphoreCreateMutex();
    s_initialized = true;
    ESP_LOGI(TAG, "设置加载完成: 亮度=%u%%, 音量=%u%%, 静音=%d, 超时=%us, 城市=%s",
             (unsigned)s_cached.brightness, (unsigned)s_cached.volume,
             s_cached.muted ? 1 : 0, (unsigned)s_cached.screen_timeout_sec,
             s_cached.weather_city_id);
    return ESP_OK;
}

void settings_store_get(app_settings_t *out)
{
    if (out != NULL) {
        *out = s_cached;
    }
}

esp_err_t settings_store_save_brightness(uint8_t brightness)
{
    uint8_t clean = sanitize_brightness(brightness);
    if (s_cached.brightness == clean) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.brightness = clean;
    if (s_lock) xSemaphoreGive(s_lock);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u8(handle, KEY_BRIGHTNESS, clean);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

esp_err_t settings_store_save_volume(uint8_t volume)
{
    uint8_t clean = sanitize_volume(volume);
    if (s_cached.volume == clean) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.volume = clean;
    if (s_lock) xSemaphoreGive(s_lock);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u8(handle, KEY_VOLUME, clean);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

esp_err_t settings_store_save_muted(bool muted)
{
    if (s_cached.muted == muted) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.muted = muted;
    if (s_lock) xSemaphoreGive(s_lock);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u8(handle, KEY_MUTED, muted ? 1U : 0U);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

bool settings_store_is_valid_voice_lang(uint8_t lang)
{
    return lang == 0U || lang == 1U;
}

esp_err_t settings_store_save_voice_lang(uint8_t lang)
{
    if (!settings_store_is_valid_voice_lang(lang)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_cached.voice_lang == lang) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.voice_lang = lang;
    if (s_lock) xSemaphoreGive(s_lock);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u8(handle, KEY_VOICE_LANG, lang);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

esp_err_t settings_store_save_clock_24h(bool clock_24h)
{
    if (s_cached.clock_24h == clock_24h) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.clock_24h = clock_24h;
    if (s_lock) xSemaphoreGive(s_lock);
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u8(handle, KEY_CLOCK_24H, clock_24h ? 1U : 0U);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

esp_err_t settings_store_save_timeout_sec(uint16_t timeout_sec)
{    if (!settings_store_is_valid_timeout(timeout_sec)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_cached.screen_timeout_sec == timeout_sec) {
        return ESP_OK;
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cached.screen_timeout_sec = timeout_sec;
    if (s_lock) xSemaphoreGive(s_lock);

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_u16(handle, KEY_TIMEOUT_SEC, timeout_sec);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);
    return ret;
}

esp_err_t settings_store_save_city_id(const char *city_id)
{
    if (!settings_store_is_valid_city_id(city_id)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (strcmp(s_cached.weather_city_id, city_id) == 0) {
        return ESP_OK;
    }

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_str(handle, KEY_CITY_ID, city_id);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);

    if (ret == ESP_OK) {
        snprintf(s_cached.weather_city_id, sizeof(s_cached.weather_city_id), "%s", city_id);
    }
    return ret;
}

bool settings_store_is_valid_market_instrument(const char *instrument)
{
    return market_instrument_is_valid(instrument);
}

esp_err_t settings_store_save_market_instrument(const char *instrument)
{
    if (!settings_store_is_valid_market_instrument(instrument)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (strcmp(s_cached.market_instrument, instrument) == 0) {
        return ESP_OK;
    }

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_set_str(handle, KEY_MARKET_INST, instrument);
    if (ret == ESP_OK) {
        ret = nvs_commit(handle);
    }
    nvs_close(handle);

    if (ret == ESP_OK) {
        snprintf(s_cached.market_instrument, sizeof(s_cached.market_instrument), "%s", instrument);
    }
    return ret;
}
