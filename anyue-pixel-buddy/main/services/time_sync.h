#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TIME_SYNC_SERVER_MAX        40
#define TIME_SYNC_MAX_SERVERS       4
#define TIME_SYNC_TZ_MAX            24

/* 系统时间早于此值视为「尚未校准」（2020-09-13） */
#define TIME_SYNC_VALID_EPOCH       1600000000LL

/* SNTP 写回 RTC 的最小时间偏差（秒）与周期刷新阈值（6 小时） */
#define TIME_SYNC_RTC_DRIFT_SEC     2LL
#define TIME_SYNC_RTC_PERIODIC_SEC  (6LL * 3600LL)

/**
 * @brief 时间同步状态
 */
typedef enum {
    TIME_INVALID = 0,          /*!< 系统时间无效，等待网络校时 */
    TIME_RESTORED_FROM_RTC,    /*!< 开机已从 PCF85063 恢复有效时间 */
    TIME_SYNCING,              /*!< 正在执行 SNTP 校时 */
    TIME_SYNCED,               /*!< 已完成 SNTP 网络校时 */
    TIME_SYNC_FAILED,          /*!< SNTP 校时失败，等待退避重试 */
} time_sync_state_t;

/**
 * @brief 时间同步状态快照
 */
typedef struct {
    time_sync_state_t state;
    int64_t last_sync_unix;       /*!< 最近一次 SNTP 成功 UTC 秒，0 表示从未网络校时 */
    int64_t last_rtc_write_unix;  /*!< 最近一次写入 PCF85063 的 UTC 秒 */
    uint32_t sync_success_count;  /*!< SNTP 成功次数 */
    uint32_t sync_fail_count;     /*!< SNTP 超时/失败次数 */
    uint8_t retry_attempt;        /*!< 当前失败退避次数 */
    bool rtc_restored;            /*!< 开机是否成功从硬件 RTC 恢复系统时间 */
    bool rtc_integrity_ok;        /*!< PCF85063 OS 标志与时间校验是否有效 */
    char server[TIME_SYNC_SERVER_MAX];
    char tz[TIME_SYNC_TZ_MAX];
} time_sync_status_t;

typedef void (*time_sync_notify_cb_t)(int64_t synced_unix);

/**
 * @brief 校验硬件 RTC 日历时间并换算为 Unix 时间戳（按当前 TZ 解释）
 */
bool time_sync_validate_rtc_tm(const struct tm *tm_val, bool integrity_ok, time_t *out_epoch);

/**
 * @brief 判断本次 SNTP 同步后是否需要回写 PCF85063（避免高频/每秒写入）
 */
bool time_sync_should_write_rtc(bool rtc_integrity_ok,
                                int64_t rtc_epoch,
                                int64_t now_epoch,
                                int64_t last_rtc_write_unix);

/**
 * @brief 根据连续失败次数计算退避等待秒数（30s -> 60s -> 120s -> 300s -> 600s）
 */
uint32_t time_sync_backoff_sec(uint8_t attempt);

/**
 * @brief 单服务器兼容初始化入口
 */
esp_err_t time_sync_init(const char *server, const char *tz);

/**
 * @brief 多服务器 SNTP 初始化（仅初始化一次，优先使用传入列表，不足由默认补全）
 */
esp_err_t time_sync_init_servers(const char *const *servers, size_t count, const char *tz);

/**
 * @brief 注册时间校时成功通知回调（用于联动 Calendar Service 等）
 */
void time_sync_set_notify_cb(time_sync_notify_cb_t cb);

/**
 * @brief 运行期修改时区（会立即影响本地时间换算）
 */
esp_err_t time_sync_set_timezone(const char *tz);

/**
 * @brief Wi-Fi GOT_IP 或重连后触发重新校时（不重复初始化 SNTP）
 */
void time_sync_request(void);

/**
 * @brief 读取状态快照（线程安全）
 */
void time_sync_get_status(time_sync_status_t *out);

/**
 * @brief 状态枚举的可读中文名称
 */
const char *time_sync_state_name(time_sync_state_t state);

/**
 * @brief 系统时间是否已被校准（晚于 TIME_SYNC_VALID_EPOCH）
 */
bool time_sync_is_valid(void);

/**
 * @brief 读取本地时间
 *
 * @return ESP_ERR_INVALID_STATE 表示系统时间尚未校准，out 中为不可信值
 */
esp_err_t time_sync_get_local(struct tm *out);

#ifdef __cplusplus
}
#endif
