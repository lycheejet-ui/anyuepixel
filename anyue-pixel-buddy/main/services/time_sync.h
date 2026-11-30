#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TIME_SYNC_SERVER_MAX    40
#define TIME_SYNC_TZ_MAX        24

/* 系统时间早于此值视为「尚未校准」（2020-09-13） */
#define TIME_SYNC_VALID_EPOCH   1600000000LL

/**
 * @brief 时间同步状态
 */
typedef enum {
    TIME_SYNC_STATE_IDLE = 0,     /*!< 未启动 */
    TIME_SYNC_STATE_WAITING_NET,  /*!< 已就绪，等待网络 */
    TIME_SYNC_STATE_SYNCED,       /*!< 已完成至少一次同步 */
    TIME_SYNC_STATE_FAILED,       /*!< 上次同步失败 */
} time_sync_state_t;

/**
 * @brief 时间同步状态快照
 */
typedef struct {
    time_sync_state_t state;
    int64_t last_sync_unix;       /*!< 最近一次同步的 UTC 秒，0 表示从未同步 */
    bool rtc_restored;            /*!< 开机是否成功从硬件 RTC 恢复系统时间 */
    char server[TIME_SYNC_SERVER_MAX];
    char tz[TIME_SYNC_TZ_MAX];
} time_sync_status_t;

/**
 * @brief 校验硬件 RTC 日历时间并换算为 Unix 时间戳（按当前 TZ 解释）
 *
 * @param tm_val       RTC 读出的本地日历时间
 * @param integrity_ok PCF85063 振荡器完整性标志（false 表示掉电或未校准）
 * @param out_epoch    校验通过时输出对应的 UTC 秒
 * @return true 表示有效且不早于 TIME_SYNC_VALID_EPOCH
 */
bool time_sync_validate_rtc_tm(const struct tm *tm_val, bool integrity_ok, time_t *out_epoch);

/**
 * @brief 初始化 SNTP 客户端并设置本地时区
 *
 * 非阻塞：初始化后由 SNTP 自行按轮询周期同步；同步成功会同时写入 PCF85063 硬件 RTC。
 *
 * @param server NTP 服务器，NULL 使用默认 "pool.ntp.org"
 * @param tz     POSIX 时区串，NULL 使用默认 "CST-8"（Asia/Shanghai）
 */
esp_err_t time_sync_init(const char *server, const char *tz);

/**
 * @brief 运行期修改时区（会立即影响本地时间换算）
 */
esp_err_t time_sync_set_timezone(const char *tz);

/**
 * @brief 请求立即重新同步（网络恢复后调用）
 */
void time_sync_request(void);

/**
 * @brief 读取状态快照（线程安全）
 */
void time_sync_get_status(time_sync_status_t *out);

/**
 * @brief 状态枚举的可读名称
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
