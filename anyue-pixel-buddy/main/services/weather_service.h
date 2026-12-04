#pragma once

#include "esp_err.h"
#include "weather_cities.h"
#include "weather_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动 ShowAPI 直连异步天气后台服务（非阻塞恢复 NVS 缓存 + 错峰调度）
 */
esp_err_t weather_service_init(void);

/**
 * @brief 读取当前天气快照（线程安全，绝不阻塞 UI 任务）
 */
void weather_service_get_snapshot(weather_snapshot_t *out);

/**
 * @brief Wi-Fi GOT_IP 后调用：按城市最近成功时间戳判断是否 >4h 并做防重/错峰补拉
 */
void weather_service_on_wifi_connected(void);

/**
 * @brief SNTP 校时成功后通知天气服务刷新派生判据
 */
void weather_service_on_time_valid(void);

/**
 * @brief 兼容接口空操作：打开天气页面绝不自动发起额外请求
 */
void weather_service_request_refresh_if_stale(void);

/**
 * @brief 确认切换城市：持久化至 NVS、立即清除旧城市视图并按需发 1 次新城市请求
 */
esp_err_t weather_service_set_city(const char *city_id);

#ifdef __cplusplus
}
#endif
