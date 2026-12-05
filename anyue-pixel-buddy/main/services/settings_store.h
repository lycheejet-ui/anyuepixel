#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_DEFAULT_BRIGHTNESS     65U
#define SETTINGS_DEFAULT_VOLUME         60U
#define SETTINGS_DEFAULT_MUTED          false
#define SETTINGS_DEFAULT_TIMEOUT_SEC    60U
#define SETTINGS_CITY_ID_MAX            32U
#define SETTINGS_INSTRUMENT_MAX         16U
#define SETTINGS_DEFAULT_INSTRUMENT     "SSE:000001"
#define SETTINGS_DEFAULT_VOICE_LANG     1U  /* 0=粤语，1=普通话（粤语 TTS 暂不可用） */
#define SETTINGS_DEFAULT_CLOCK_24H      true

/**
 * @brief 系统级持久化设置
 */
typedef struct {
    uint8_t brightness;                 /*!< AMOLED 亮度 (10 ~ 100) */
    uint8_t volume;                     /*!< 扬声器主音量 (0 ~ 100) */
    bool muted;                         /*!< 是否静音 */
    uint16_t screen_timeout_sec;        /*!< 息屏超时秒数 (30/60/120/180/300/600/900) */
    uint8_t voice_lang;                 /*!< 助手回复语言：0=粤语，1=普通话 */
    bool clock_24h;                     /*!< 日历时钟制式：true=24 小时 */
    char weather_city_id[SETTINGS_CITY_ID_MAX]; /*!< 天气默认城市标识 */
    char market_instrument[SETTINGS_INSTRUMENT_MAX]; /*!< 默认关注股票代码 */
} app_settings_t;

/**
 * @brief 初始化系统设置存储（从 NVS 加载并校验范围）
 */
esp_err_t settings_store_init(void);

/**
 * @brief 获取当前缓存的系统设置快照
 */
void settings_store_get(app_settings_t *out);

/**
 * @brief 判断超时秒数是否在允许档位内
 */
bool settings_store_is_valid_timeout(uint16_t timeout_sec);

/**
 * @brief 仅在值发生变化时将亮度写入 NVS
 */
esp_err_t settings_store_save_brightness(uint8_t brightness);

/**
 * @brief 仅在值发生变化时将音量写入 NVS
 */
esp_err_t settings_store_save_volume(uint8_t volume);

/**
 * @brief 仅在值发生变化时将静音状态写入 NVS
 */
esp_err_t settings_store_save_muted(bool muted);

/**
 * @brief 判断城市标识是否合法（[a-zA-Z0-9_-]，长度 1~31）
 */
bool settings_store_is_valid_city_id(const char *city_id);

/**
 * @brief 仅在值发生变化时将息屏超时时间写入 NVS
 */
esp_err_t settings_store_save_timeout_sec(uint16_t timeout_sec);

/**
 * @brief 仅在值发生变化时将天气城市标识写入 NVS
 */
esp_err_t settings_store_save_city_id(const char *city_id);

/**
 * @brief 判断股票代码是否合法（交易所:代码，如 SSE:000001）
 */
bool settings_store_is_valid_market_instrument(const char *instrument);

/**
 * @brief 仅在值发生变化时将关注股票写入 NVS
 */
esp_err_t settings_store_save_market_instrument(const char *instrument);

/**
 * @brief 语音回复语言是否合法（0=粤语，1=普通话）
 */
bool settings_store_is_valid_voice_lang(uint8_t lang);

/**
 * @brief 仅在值发生变化时将语音语言写入 NVS
 */
esp_err_t settings_store_save_voice_lang(uint8_t lang);

/** 仅在值发生变化时保存 12/24 小时制 */
esp_err_t settings_store_save_clock_24h(bool clock_24h);

#ifdef __cplusplus
}
#endif
