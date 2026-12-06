#include <stdio.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "api_client.h"
#include "board_audio.h"
#include "board_display.h"
#include "board_imu.h"
#include "board_keys.h"
#include "board_pmu.h"
#include "board_rtc.h"
#include "calendar_service.h"
#include "api_config.h"
#include "chat_config.h"
#include "chat_console.h"
#include "chat_service.h"
#include "market_service.h"
#include "pet_state.h"
#include "power_manager.h"
#include "settings_store.h"
#include "time_sync.h"
#include "ui_hw_baseline.h"
#include "ui_splash.h"
#include "voice_pipeline.h"
#include "voice_service.h"
#include "weather_service.h"
#include "wifi_manager.h"

static const char *TAG = "app_main";

static void on_time_synced_notify(int64_t synced_unix)
{
    (void)synced_unix;
    weather_service_on_time_valid();
    (void)calendar_service_request_refresh();
}

void app_main(void)
{
    // 1. 初始化 NVS 存储并加载持久化系统设置
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_ERROR_CHECK(settings_store_init());

    static app_settings_t settings;
    settings_store_get(&settings);
    ESP_ERROR_CHECK(api_config_init());
    static api_cfg_t chat_cfg;
    api_config_get(API_SVC_CHAT, &chat_cfg);
    chat_set_model(chat_cfg.model);
    /* DeepSeek TTS 实测不支持粤语发音（粤语字按国语读），暂时固定国语 */
    chat_set_language(CHAT_LANG_MANDARIN);

    // 2. 初始化显示、触摸与共享 I2C1 总线（面板保持 DISPOFF 纯黑，等待动画首帧）
    if (board_display_init() == NULL) {
        ESP_LOGE(TAG, "显示初始化失败，停止启动");
        return;
    }

    // 3. 在共享 I2C1 / I2S1 / GPIO 上依次初始化各硬件外设（单项失败不阻塞基线启动）
    ESP_LOGI(TAG, "BSP 外设自检: PMU=%s, RTC=%s, IMU=%s, AUDIO=%s, KEYS=%s",
             board_pmu_init() == ESP_OK ? "PASS" : "FAIL",
             board_rtc_init() == ESP_OK ? "PASS" : "FAIL",
             board_imu_init() == ESP_OK ? "PASS" : "FAIL",
             board_audio_init((int)settings.volume, settings.muted) == ESP_OK ? "PASS" : "FAIL",
             board_keys_init() == ESP_OK ? "PASS" : "FAIL");

    // 4. 启动共享电源管理与息屏/按键轮询服务
    ESP_ERROR_CHECK(power_manager_init());

    // 5. 数字宠物状态（NVS 持久化，离线优先）
    if (pet_state_init() != ESP_OK) {
        ESP_LOGW(TAG, "宠物状态初始化失败，本次互动数据不会保存");
    }

    // 6. 网络基础：Wi-Fi 连接管理、SNTP 校时、后端 API 客户端
    //    三者均为非阻塞初始化，失败不阻断本地功能（宠物与本地记录离线优先）
    if (wifi_manager_init() != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi 服务初始化失败，设备将以离线模式运行");
    }
    const char *ntp_servers[4] = {
        CONFIG_ANYUE_NTP_SERVER,
        CONFIG_ANYUE_NTP_SERVER_2,
        CONFIG_ANYUE_NTP_SERVER_3,
        CONFIG_ANYUE_NTP_SERVER_4,
    };
    if (time_sync_init_servers(ntp_servers, 4U, "CST-8") != ESP_OK) {
        ESP_LOGW(TAG, "SNTP 初始化失败，时间将仅依赖硬件 RTC");
    }

    api_client_config_t api_cfg = {0};
    snprintf(api_cfg.base_url, sizeof(api_cfg.base_url), "%s", CONFIG_ANYUE_API_BASE_URL);
    snprintf(api_cfg.device_token, sizeof(api_cfg.device_token), "%s", CONFIG_ANYUE_API_DEVICE_TOKEN);
    api_cfg.timeout_ms = 8000;
    api_cfg.max_attempts = 3;
    api_cfg.retry_delay_ms = 500;
    if (api_client_init(&api_cfg) != ESP_OK) {
        ESP_LOGW(TAG, "后端地址无效，天气/行情/语音功能将不可用");
    }
    if (weather_service_init() != ESP_OK) {
        ESP_LOGW(TAG, "天气服务初始化失败");
    }
    if (calendar_service_init() != ESP_OK) {
        ESP_LOGW(TAG, "日历服务初始化失败");
    }
    time_sync_set_notify_cb(on_time_synced_notify);
    if (market_service_init() != ESP_OK) {
        ESP_LOGW(TAG, "行情服务初始化失败");
    }
    if (voice_service_init() != ESP_OK) {
        ESP_LOGW(TAG, "语音服务初始化失败");
    }
    if (chat_service_init() != ESP_OK) {
        ESP_LOGW(TAG, "DeepSeek 对话服务初始化失败");
    }
    if (voice_pipeline_init() != ESP_OK) {
        ESP_LOGW(TAG, "语音流水线初始化失败");
    }
    if (chat_console_init() != ESP_OK) {
        ESP_LOGW(TAG, "开发控制台未启用");
    }

    // 7. 在 LVGL 互斥锁保护下构建主界面与开机品牌动画
    if (board_display_lock(-1)) {
        ui_hw_baseline_create();
        ui_splash_play_boot();
        board_display_unlock();
    } else {
        ESP_LOGE(TAG, "获取 LVGL 锁失败");
        return;
    }

    // 8. 刷新纯黑开机首帧后开启面板 DISPON 并直设持久化亮度
    if (board_display_enable_output((int)settings.brightness) != ESP_OK) {
        ESP_LOGW(TAG, "开启面板显示输出失败");
    }

    ESP_LOGI(TAG, "ANYUE PIXEL BUDDY 启动完成 (t=%lld ms, 网络层就绪=%d, DMA 可用=%u B, 最大连续块=%u B, PSRAM 可用=%u B)",
             (long long)(esp_timer_get_time() / 1000LL),
             wifi_manager_is_ready() ? 1 : 0,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}
