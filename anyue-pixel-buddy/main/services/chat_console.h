#pragma once

/*
 * 开发调试串口控制台（仅 V1 工程验证用）
 *
 * 提供：
 *   chat.send <文本>   提交一次真实 DeepSeek 对话（走正式 Chat Service）
 *   chat.clear         清空 RAM 中的多轮上下文
 *   chat.state         打印状态、上下文轮数与 token 计数
 *
 * 生产固件必须关闭 CONFIG_ANYUE_CHAT_DEV_CONSOLE。
 */

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t chat_console_init(void);

#ifdef __cplusplus
}
#endif
