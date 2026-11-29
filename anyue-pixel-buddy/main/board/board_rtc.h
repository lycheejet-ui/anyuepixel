#pragma once

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 PCF85063ATL 硬件 RTC（挂载于 BSP 共享 I2C1 总线 0x51）
 *
 * @return esp_err_t ESP_OK 表示初始化成功
 */
esp_err_t board_rtc_init(void);

/**
 * @brief 检查 RTC 是否就绪
 */
bool board_rtc_is_ready(void);

/**
 * @brief 从 PCF85063 读取时间
 *
 * @param[out] out_tm           输出的日历时间结构体
 * @param[out] out_integrity_ok true 表示振荡器完整性有效（OS 位为 0），false 表示曾掉电或未校准
 * @return esp_err_t ESP_OK 表示 I2C 读取成功
 */
esp_err_t board_rtc_get_time(struct tm *out_tm, bool *out_integrity_ok);

/**
 * @brief 向 PCF85063 写入日历时间（同时清除 OS 掉电标志位）
 *
 * @param[in] in_tm 要写入的时间结构体
 * @return esp_err_t ESP_OK 表示写入成功
 */
esp_err_t board_rtc_set_time(const struct tm *in_tm);

#ifdef __cplusplus
}
#endif
