#pragma once

/*
 * 后端契约（设备侧视图）
 *
 * ESP32 只访问自建 HTTPS 网关，第三方密钥全部留在服务端。
 * 本文件只定义路径、字段约束与设备侧数据结构；JSON 解析由各应用模块负责。
 * 完整的请求/响应示例见仓库根目录 BACKEND_API.md。
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define API_PATH_WEATHER          "/v1/weather"
#define API_PATH_CALENDAR         "/v1/calendar"
#define API_PATH_MARKET_QUOTE     "/v1/market/quote"
#define API_PATH_MARKET_LOOKUP    "/v1/market/lookup"
#define API_PATH_ASSISTANT_TURN   "/v1/assistant/turn"

#define API_CITY_MAX        32
#define API_CITY_NAME_MAX   40
#define API_NAME_MAX        40
#define API_INSTRUMENT_MAX  16
#define API_CONDITION_MAX   24
#define API_ALMANAC_MAX     64

/* 金额统一用「千分之一」定点整数传输与保存，避免设备端浮点格式化依赖 */
typedef int32_t api_milli_t;

/**
 * @brief 天气快照（GET /v1/weather?city_id=...）
 */
typedef struct {
    char city[API_CITY_MAX];           /*!< 城市标识，如 guangzhou */
    char city_name[API_CITY_NAME_MAX]; /*!< 城市中文显示名，如 广州 */
    char condition[API_CONDITION_MAX]; /*!< 中文天气描述（condition_text_zh / condition），如 多云 */
    char icon[8];                      /*!< 图标代码（condition_code / icon），如 04d */
    int16_t temp_c;                    /*!< 当前温度 ℃（temperature_c / temp_c） */
    int16_t temp_max_c;                /*!< 当日最高温 ℃ */
    int16_t temp_min_c;                /*!< 当日最低温 ℃ */
    bool has_range;                    /*!< 是否包含有效最高/最低温范围 */
    int16_t feels_like_c;              /*!< 体感温度 ℃ */
    uint8_t humidity_pct;              /*!< 相对湿度 % */
    int64_t observed_at;               /*!< 实况观测时间（UTC 秒） */
    int64_t updated_at;                /*!< 网关缓存数据更新时间（UTC 秒） */
    char forecast_date[16];            /*!< 预报对应本地日期 YYYY-MM-DD */
    char source[24];                   /*!< 数据来源与归因，如 QWeather */
    bool is_stale;                     /*!< 后端明确标记为陈旧缓存 */
    char data_status[16];              /*!< ok / stale */
} api_weather_t;

/**
 * @brief 日历与权威黄历快照（GET /v1/calendar?date=YYYY-MM-DD&tz=Asia/Shanghai）
 */
typedef struct {
    char date[16];                     /*!< 公历日期 YYYY-MM-DD */
    char yi[API_ALMANAC_MAX];          /*!< 权威黄历宜，如 祭祀 · 出行 */
    char ji[API_ALMANAC_MAX];          /*!< 权威黄历忌，如 动土 · 安葬 */
} api_almanac_t;

/**
 * @brief 行情快照（GET /v1/market/quote?instrument=...）
 */
typedef struct {
    char instrument[API_INSTRUMENT_MAX]; /*!< 内部标识，如 SSE:000001 */
    char name[API_NAME_MAX];             /*!< 显示名，如 上证指数 */
    api_milli_t last;                    /*!< 最新价 ×1000 */
    api_milli_t change;                  /*!< 涨跌额 ×1000 */
    int16_t change_pct_bp;               /*!< 涨跌幅，基点（1% = 100） */
    bool market_open;                    /*!< 是否在交易时段 */
    bool delayed;                        /*!< true 表示延迟行情，界面必须标注 */
    int64_t quote_at;                    /*!< 报价时间戳（UTC 秒） */
} api_quote_t;

/**
 * @brief 代码解析结果（GET /v1/market/lookup?code=...）
 */
typedef struct {
    char instrument[API_INSTRUMENT_MAX];
    char name[API_NAME_MAX];
    bool ambiguous;                 /*!< 同一代码对应多个市场，需要用户确认 */
} api_instrument_t;

#ifdef __cplusplus
}
#endif
