/*
 * 统一 JSON 安全解析辅助实现
 *
 * 不依赖 FreeRTOS / ESP-IDF 专有头文件，可直接纳入主机侧纯 C 单元测试。
 */

#include "json_util.h"

#include <math.h>
#include <string.h>

/* IEEE-754 double 可精确表达的最大整数边界 (2^53 - 1) */
#define JSON_DOUBLE_EXACT_INT_MAX 9007199254740991LL

bool json_util_is_valid_utf8(const char *s, size_t len)
{
    if (s == NULL) {
        return false;
    }

    size_t i = 0;
    while (i < len) {
        uint8_t b0 = (uint8_t)s[i];
        if (b0 == 0U) {
            return false;
        }
        if (b0 <= 0x7FU) {
            i += 1U;
            continue;
        }

        if ((b0 >= 0xC2U) && (b0 <= 0xDFU)) {
            if (i + 1U >= len) {
                return false;
            }
            uint8_t b1 = (uint8_t)s[i + 1U];
            if ((b1 & 0xC0U) != 0x80U) {
                return false;
            }
            i += 2U;
        } else if ((b0 >= 0xE0U) && (b0 <= 0xEFU)) {
            if (i + 2U >= len) {
                return false;
            }
            uint8_t b1 = (uint8_t)s[i + 1U];
            uint8_t b2 = (uint8_t)s[i + 2U];
            if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) {
                return false;
            }
            /* 禁止过长编码 (E0 + <A0) 与 UTF-16 代理区 (ED + >=A0) */
            if ((b0 == 0xE0U && b1 < 0xA0U) || (b0 == 0xEDU && b1 >= 0xA0U)) {
                return false;
            }
            i += 3U;
        } else if ((b0 >= 0xF0U) && (b0 <= 0xF4U)) {
            if (i + 3U >= len) {
                return false;
            }
            uint8_t b1 = (uint8_t)s[i + 1U];
            uint8_t b2 = (uint8_t)s[i + 2U];
            uint8_t b3 = (uint8_t)s[i + 3U];
            if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) {
                return false;
            }
            /* 禁止过长编码 (F0 + <90) 与超 Unicode 上界 U+10FFFF (F4 + >=90) */
            if ((b0 == 0xF0U && b1 < 0x90U) || (b0 == 0xF4U && b1 >= 0x90U)) {
                return false;
            }
            i += 4U;
        } else {
            return false;
        }
    }
    return true;
}

cJSON *json_util_parse_object(const char *body, size_t body_len, size_t max_len)
{
    size_t limit = (max_len == 0U) ? JSON_UTIL_MAX_BODY_BYTES : max_len;
    if (body == NULL || body_len == 0U || body_len > limit) {
        return NULL;
    }
    if (!json_util_is_valid_utf8(body, body_len)) {
        return NULL;
    }

    cJSON *root = cJSON_ParseWithLength(body, body_len);
    if (root == NULL) {
        return NULL;
    }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

bool json_util_get_string(const cJSON *obj, const char *key,
                          char *out, size_t out_size, bool allow_empty)
{
    if (obj == NULL || key == NULL || out == NULL || out_size == 0U) {
        return false;
    }

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        return false;
    }

    size_t len = strlen(item->valuestring);
    if (!allow_empty && len == 0U) {
        return false;
    }
    if (len >= out_size) {
        return false;
    }
    if (!json_util_is_valid_utf8(item->valuestring, len)) {
        return false;
    }

    memcpy(out, item->valuestring, len + 1U);
    return true;
}

bool json_util_get_int64(const cJSON *obj, const char *key,
                         int64_t min_val, int64_t max_val, int64_t *out)
{
    if (obj == NULL || key == NULL || out == NULL || min_val > max_val) {
        return false;
    }
    if (min_val < -JSON_DOUBLE_EXACT_INT_MAX || max_val > JSON_DOUBLE_EXACT_INT_MAX) {
        return false;
    }

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsNumber(item)) {
        return false;
    }

    double v = item->valuedouble;
    if (!isfinite(v) || trunc(v) != v) {
        return false;
    }
    if (v < (double)min_val || v > (double)max_val) {
        return false;
    }

    *out = (int64_t)v;
    return true;
}

bool json_util_get_bool(const cJSON *obj, const char *key, bool *out)
{
    if (obj == NULL || key == NULL || out == NULL) {
        return false;
    }

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsBool(item)) {
        return false;
    }

    *out = cJSON_IsTrue(item) ? true : false;
    return true;
}
