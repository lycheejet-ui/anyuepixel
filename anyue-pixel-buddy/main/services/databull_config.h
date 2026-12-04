#pragma once

/*
 * DataBull 行情直连集中配置头文件
 *
 * - 若本地存在 databull_secrets.h，则自动加载真实 DATABULL_API_TOKEN；
 * - 若不存在，则回退为空字符串，保证仓库干净检出时也能编译并清晰提示 NOT_CONFIGURED。
 * - 刷新间隔等全局 MVP 参数集中于此定义，禁止散落在多份源文件中。
 */

#if defined(__has_include)
#if __has_include("databull_secrets.h")
#include "databull_secrets.h"
#endif
#endif

#ifndef DATABULL_API_TOKEN
#define DATABULL_API_TOKEN ""
#endif

#define DATABULL_ENDPOINT_BASE        "https://api.databull.cn/cn/stock/tick"
#define DATABULL_DEFAULT_SYMBOL       "000001"
#define DATABULL_DEFAULT_TICK_TYPE    "index"
#define DATABULL_DEFAULT_DISPLAY_NAME "上证指数"
#define DATABULL_DEFAULT_INSTRUMENT   "SSE:000001"

/* 默认前台刷新间隔：5 分钟（300,000 ms） */
#define MARKET_REFRESH_INTERVAL_MS    300000U

/* 响应体安全上限与 NVS 缓存版本 */
#define MARKET_MAX_BODY_BYTES         (16U * 1024U)
#define MARKET_NVS_CACHE_VERSION      1U
