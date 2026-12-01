#pragma once

#include "calendar_logic.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动异步日历黄历后台服务（按日期缓存当日权威宜忌，失败绝不伪造）
 */
esp_err_t calendar_service_init(void);

/**
 * @brief 读取当前日历黄历快照（线程安全，不阻塞 UI）
 */
void calendar_service_get_snapshot(calendar_snapshot_t *out);

/**
 * @brief 请求立即按当前本地日期拉取或刷新权威宜忌（零点翻日后由 UI 触发）
 */
esp_err_t calendar_service_request_refresh(void);

#ifdef __cplusplus
}
#endif
