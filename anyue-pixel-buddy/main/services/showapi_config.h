#pragma once

/*
 * ShowAPI 天气直连配置汇集头文件
 *
 * - 若本地存在 showapi_secrets.h，则自动加载真实 SHOWAPI_APP_KEY；
 * - 若不存在，则回退为空字符串，保证仓库干净检出时也能正常编译并进入 NOT_CONFIGURED 状态。
 */

#if defined(__has_include)
#if __has_include("showapi_secrets.h")
#include "showapi_secrets.h"
#endif
#endif

#ifndef SHOWAPI_APP_KEY
#define SHOWAPI_APP_KEY ""
#endif

#define SHOWAPI_ENDPOINT_BASE   "https://route.showapi.com/3540-1"
#define SHOWAPI_DEFAULT_CITY_ID "guangzhou"
#define SHOWAPI_TZ_POSIX        "CST-8"
