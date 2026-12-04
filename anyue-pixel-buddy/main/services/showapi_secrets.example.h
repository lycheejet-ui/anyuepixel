#pragma once

/*
 * ShowAPI（万维易源）天气预报国际版 3540 设备直连凭据模板
 *
 * 使用说明：
 *   1. 复制本文件为同目录下的 `showapi_secrets.h`（已被 .gitignore 忽略）。
 *   2. 登录 ShowAPI 控制台获取 appKey（https://www.showapi.com/console#/myApp），
 *      填入下方 `SHOWAPI_APP_KEY`。
 *   3. 严禁将 `showapi_secrets.h` 或真实 `SHOWAPI_APP_KEY` 提交到 Git 或打印到日志。
 *
 * 安全与合规提示：
 *   - 小批量固件内置 AppKey 存在从物理设备被提取的风险，不代表强密钥隔离。
 *   - 在面向商业客户或大规模礼品分发前，请向 ShowAPI 官方确认跨设备分发、
 *     终端展示及对应配额套餐的授权范围。
 */

#define SHOWAPI_APP_KEY ""
