#pragma once

/*
 * DeepSeek 密钥模板。
 *
 * 使用方法：
 *   1. 复制本文件为 deepseek_secrets.h（同目录）；
 *   2. 填入控制台创建的 API Key；
 *   3. deepseek_secrets.h 已被 .gitignore 忽略，禁止提交。
 *
 * 安全提示：
 *   - 密钥会被编入固件，物理提取 Flash 可还原，仅适用于小批量样机；
 *   - 量产必须迁移到自建网关，设备端只持有可吊销的设备凭证；
 *   - 任何日志、诊断页、错误信息都不得输出该密钥。
 */

#ifndef DEEPSEEK_SECRETS_EXAMPLE_H
#define DEEPSEEK_SECRETS_EXAMPLE_H

#define DEEPSEEK_API_KEY "sk-REPLACE_WITH_YOUR_DEEPSEEK_API_KEY"

#endif /* DEEPSEEK_SECRETS_EXAMPLE_H */
