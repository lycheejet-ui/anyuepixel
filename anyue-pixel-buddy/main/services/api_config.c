#include "api_config.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#if !CONFIG_ANYUE_PUBLIC_BUILD
#include "deepseek_secrets.h"
#include "showapi_secrets.h"
#include "databull_secrets.h"
#endif

#ifndef DEEPSEEK_API_KEY
#define DEEPSEEK_API_KEY ""
#endif
#ifndef SHOWAPI_APP_KEY
#define SHOWAPI_APP_KEY ""
#endif
#ifndef DATABULL_API_TOKEN
#define DATABULL_API_TOKEN ""
#endif

static const char *TAG = "api_cfg";
#define NVS_NS "anyue_api"

static api_cfg_t s_cfg[API_SVC_COUNT];
static SemaphoreHandle_t s_lock;

static const char *const k_names[API_SVC_COUNT] = {
    "weather", "stock", "asr", "chat", "tts",
};

static const char *const k_endpoints[API_SVC_COUNT] = {
    "https://route.showapi.com/3540-1",
    "https://api.databull.cn/cn/stock/tick",
    "https://api.deepseek.com/v1/tools/asr",
    "https://api.deepseek.com/chat/completions",
    "https://api.deepseek.com/v1/tools/tts",
};

static const char *const k_models[API_SVC_COUNT] = {
    "", "", "", "deepseek-chat", "stella",
};

const char *api_config_service_name(api_svc_t svc)
{
    return (svc < API_SVC_COUNT) ? k_names[svc] : "?";
}

const char *api_config_default_endpoint(api_svc_t svc)
{
    return (svc < API_SVC_COUNT) ? k_endpoints[svc] : "";
}

const char *api_config_default_model(api_svc_t svc)
{
    return (svc < API_SVC_COUNT) ? k_models[svc] : "";
}

static uint32_t cfg_crc(const api_cfg_t *c)
{
    api_cfg_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    memcpy(&tmp, c, sizeof(tmp));
    tmp.crc = 0U;
    return esp_rom_crc32_le(0U, (const uint8_t *)&tmp, sizeof(tmp));
}

static void defaults(api_svc_t svc, api_cfg_t *c)
{
    memset(c, 0, sizeof(*c));
    c->schema = 1U;
    c->provider = 0U;
    snprintf(c->endpoint, sizeof(c->endpoint), "%s", k_endpoints[svc]);
    snprintf(c->model, sizeof(c->model), "%s", k_models[svc]);
    const char *key = "";
#if !CONFIG_ANYUE_PUBLIC_BUILD
    if (svc == API_SVC_WEATHER) {
        key = SHOWAPI_APP_KEY;
    } else if (svc == API_SVC_STOCK) {
        key = DATABULL_API_TOKEN;
    } else {
        key = DEEPSEEK_API_KEY;
    }
#endif
    snprintf(c->key, sizeof(c->key), "%s", key);
    c->generation = 1U;
    c->crc = cfg_crc(c);
}

static void slot_key(api_svc_t svc, int slot, char *out, size_t cap)
{
    snprintf(out, cap, "s%da", (int)svc);
    out[2] = (slot == 0) ? 'a' : 'b';
}

static void active_key(api_svc_t svc, char *out, size_t cap)
{
    snprintf(out, cap, "s%dp", (int)svc);
}

static bool read_slot(nvs_handle_t h, api_svc_t svc, int slot, api_cfg_t *out)
{
    char key[8];
    slot_key(svc, slot, key, sizeof(key));
    size_t len = sizeof(*out);
    if (nvs_get_blob(h, key, out, &len) != ESP_OK || len != sizeof(*out)) {
        return false;
    }
    if (out->schema != 1U || out->crc != cfg_crc(out)) {
        return false;
    }
    return true;
}

esp_err_t api_config_init(void)
{
    if (s_lock != NULL) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    nvs_handle_t h;
    bool opened = (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK);
    for (int i = 0; i < API_SVC_COUNT; i++) {
        defaults((api_svc_t)i, &s_cfg[i]);
        if (!opened) {
            continue;
        }
        uint8_t active = 0U;
        char pkey[8];
        active_key((api_svc_t)i, pkey, sizeof(pkey));
        if (nvs_get_u8(h, pkey, &active) != ESP_OK) {
            active = 0U;
        }
        api_cfg_t tmp;
        if (read_slot(h, (api_svc_t)i, active ? 1 : 0, &tmp) ||
            read_slot(h, (api_svc_t)i, active ? 0 : 1, &tmp)) {
            s_cfg[i] = tmp;
        }
    }
    if (opened) {
        nvs_close(h);
    }
    ESP_LOGI(TAG, "API 配置已加载（每服务独立，双槽）");
    return ESP_OK;
}

void api_config_get(api_svc_t svc, api_cfg_t *out)
{
    if (out == NULL || svc >= API_SVC_COUNT) {
        return;
    }
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    *out = s_cfg[svc];
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

bool api_config_is_configured(api_svc_t svc)
{
    api_cfg_t c = {0};
    api_config_get(svc, &c);
    return c.key[0] != '\0';
}

esp_err_t api_config_save(api_svc_t svc, const api_cfg_t *cfg)
{
    if (cfg == NULL || svc >= API_SVC_COUNT || cfg->endpoint[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }

    api_cfg_t next = *cfg;
    next.schema = 1U;
    next.generation = s_cfg[svc].generation + 1U;
    next.crc = 0U;
    next.crc = cfg_crc(&next);

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        if (s_lock != NULL) {
            xSemaphoreGive(s_lock);
        }
        return err;
    }

    char pkey[8];
    active_key(svc, pkey, sizeof(pkey));
    uint8_t active = 0U;
    (void)nvs_get_u8(h, pkey, &active);
    int target = active ? 0 : 1;

    char skey[8];
    slot_key(svc, target, skey, sizeof(skey));
    err = nvs_set_blob(h, skey, &next, sizeof(next));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }

    api_cfg_t verify;
    if (err == ESP_OK) {
        size_t len = sizeof(verify);
        err = nvs_get_blob(h, skey, &verify, &len);
        if (err == ESP_OK && (len != sizeof(verify) || verify.crc != cfg_crc(&verify))) {
            err = ESP_ERR_INVALID_CRC;
        }
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(h, pkey, (uint8_t)target);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);

    if (err == ESP_OK) {
        s_cfg[svc] = next;
        ESP_LOGI(TAG, "%s 配置已保存 generation=%u", k_names[svc],
                 (unsigned)next.generation);
    } else {
        ESP_LOGW(TAG, "%s 配置保存失败: %s", k_names[svc], esp_err_to_name(err));
    }

    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
    return err;
}
