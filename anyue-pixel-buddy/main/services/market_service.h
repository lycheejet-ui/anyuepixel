#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "market_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动异步股票行情后台服务（非阻塞，仅在页面激活时周期轮询）
 */
esp_err_t market_service_init(void);

/**
 * @brief 读取当前行情快照与代码查询状态（线程安全，绝不阻塞 UI 任务）
 */
void market_service_get_snapshot(market_snapshot_t *out);

/**
 * @brief 通知后台服务当前股票页面是否处于可见活跃状态（节省息屏/后台流量与功耗）
 */
void market_service_set_active_polling(bool active);

/**
 * @brief 请求立即刷新当前关注标的行情
 */
esp_err_t market_service_request_refresh(void);

/**
 * @brief 切换关注标的并持久化到 NVS，随后立即异步拉取报价
 */
esp_err_t market_service_set_instrument(const char *instrument);

/**
 * @brief 按用户输入代码异步查询 /v1/market/lookup?code=...
 */
esp_err_t market_service_lookup_code(const char *code);

/**
 * @brief 清理上次代码查询反馈或歧义候选列表
 */
void market_service_clear_lookup_state(void);

#ifdef __cplusplus
}
#endif
