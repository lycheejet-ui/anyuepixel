#pragma once

/*
 * 统一 JSON 解析工具（基于官方 espressif/cjson）
 *
 * 工程规范（Clock & Weather / Market / Voice Assistant 共用）：
 *  1. 仅在后台服务任务中调用，严禁在 LVGL UI 任务内解析 JSON。
 *  2. 调用方必须传入明确的响应体长度上限（默认 JSON_UTIL_MAX_BODY_BYTES = 8 KB）。
 *  3. 完成字段提取与类型/边界校验后立即调用 cJSON_Delete(root)，不得长期持有 cJSON 树。
 *  4. 严格校验字段存在性、类型、null、整数范围溢出及 UTF-8 合法性。
 *  5. 音频 WAV 等二进制数据禁止采用 JSON Base64 传输，须走独立二进制 HTTP 传输。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JSON_UTIL_MAX_BODY_BYTES    (8U * 1024U)

/**
 * @brief 校验缓冲区是否为合法 RFC 3629 UTF-8 字符串（不含 NUL 截断前后的非法编码）
 */
bool json_util_is_valid_utf8(const char *s, size_t len);

/**
 * @brief 解析定长 JSON 文本并校验根节点为 JSON Object
 *
 * @param body     响应体缓冲
 * @param body_len 实际字节长度
 * @param max_len  允许的最大长度（0 时使用 JSON_UTIL_MAX_BODY_BYTES）
 * @return 成功返回 cJSON 对象根指针（调用方负责 cJSON_Delete），失败返回 NULL
 */
cJSON *json_util_parse_object(const char *body, size_t body_len, size_t max_len);

/**
 * @brief 从 JSON 对象提取字符串字段并校验 UTF-8 与缓冲区容量
 *
 * 拒绝缺失字段、null、非字符串、非法 UTF-8 或超过 out_size 的超长字符串。
 */
bool json_util_get_string(const cJSON *obj, const char *key,
                          char *out, size_t out_size, bool allow_empty);

/**
 * @brief 从 JSON 对象提取精确整数字段并校验闭区间范围 [min_val, max_val]
 *
 * 拒绝缺失字段、null、bool、字符串、非有限值、含小数位或超出范围的数值。
 */
bool json_util_get_int64(const cJSON *obj, const char *key,
                         int64_t min_val, int64_t max_val, int64_t *out);

/**
 * @brief 从 JSON 对象提取布尔字段
 */
bool json_util_get_bool(const cJSON *obj, const char *key, bool *out);

#ifdef __cplusplus
}
#endif
