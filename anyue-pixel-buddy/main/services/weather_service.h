#pragma once

#include "esp_err.h"
#include "weather_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动异步天气后台服务（非阻塞，30 分钟周期刷新）
 */
esp_err_t weather_service_init(void);

/**
 * @brief 读取当前天气快照（线程安全，绝不阻塞 UI 任务）
 */
void weather_service_get_snapshot(weather_snapshot_t *out);

/**
 * @brief 投递立即刷新请求（安全供 UI 任务调用）
 */
esp_err_t weather_service_request_refresh(void);

/**
 * @brief 进入页面时调用：仅在无缓存或缓存过期时刷新，命中有效缓存直接跳过
 */
void weather_service_request_refresh_if_stale(void);

/**
 * @brief Wi-Fi GOT_IP 后调用：首次或重连且缓存过期时触发刷新
 */
void weather_service_on_wifi_connected(void);

/**
 * @brief 切换城市并持久化到 NVS，随后立即异步拉取新城市天气
 */
esp_err_t weather_service_set_city(const char *city_id);

#ifdef __cplusplus
}
#endif
