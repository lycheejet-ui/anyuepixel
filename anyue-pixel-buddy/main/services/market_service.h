#pragma once

/*
 * 异步 DataBull A 股行情后台服务（默认上证指数 000001 / index）
 *
 * - 开机非阻塞恢复 NVS 缓存。
 * - 所有 HTTPS 请求与 JSON 解析均在独立 FreeRTOS 后台任务完成，绝不阻塞 UI 任务。
 * - 严格遵守前台 5 分钟缓存刷新策略与并发请求去重。
 */

#include <stdbool.h>
#include "esp_err.h"
#include "market_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化行情后台服务并尝试恢复 NVS 缓存
 */
esp_err_t market_service_init(void);

/**
 * @brief 读取当前行情快照（线程安全，绝不阻塞 UI 任务）
 */
void market_service_get_snapshot(market_snapshot_t *out);

/**
 * @brief 通知后台服务 Market 页面是否处于前台激活状态
 */
void market_service_set_active_polling(bool active);

/**
 * @brief 由 wifi_manager 在 IP_EVENT_STA_GOT_IP 后调用
 */
void market_service_on_wifi_connected(void);

/** 配置变更后立即刷新当前股票代码 */
void market_service_request_refresh(void);

#ifdef __cplusplus
}
#endif
