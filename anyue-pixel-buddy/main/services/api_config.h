#pragma once

/*
 * 运行期 API 配置：每服务独立、NVS 双槽 + 活动指针。
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    API_SVC_WEATHER = 0,
    API_SVC_STOCK,
    API_SVC_ASR,
    API_SVC_CHAT,
    API_SVC_TTS,
    API_SVC_COUNT
} api_svc_t;

#define API_CFG_ENDPOINT_MAX 128U
#define API_CFG_KEY_MAX      192U
#define API_CFG_MODEL_MAX    48U

typedef struct {
    uint8_t schema;
    uint8_t provider;
    char endpoint[API_CFG_ENDPOINT_MAX];
    char key[API_CFG_KEY_MAX];
    char model[API_CFG_MODEL_MAX];
    uint32_t generation;
    uint32_t crc;
} api_cfg_t;

esp_err_t api_config_init(void);
void api_config_get(api_svc_t svc, api_cfg_t *out);
esp_err_t api_config_save(api_svc_t svc, const api_cfg_t *cfg);
bool api_config_is_configured(api_svc_t svc);
const char *api_config_service_name(api_svc_t svc);
const char *api_config_default_endpoint(api_svc_t svc);
const char *api_config_default_model(api_svc_t svc);

#ifdef __cplusplus
}
#endif
