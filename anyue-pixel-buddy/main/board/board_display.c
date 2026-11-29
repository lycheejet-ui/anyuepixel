#include "board_display.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"

static const char *TAG = "board_display";

static int clamp_percent(int val, int min_val, int max_val)
{
    if (val < min_val) {
        return min_val;
    }
    if (val > max_val) {
        return max_val;
    }
    return val;
}

lv_display_t *board_display_init(void)
{
    lv_display_t *disp = bsp_display_start();
    if (disp == NULL) {
        ESP_LOGE(TAG, "bsp_display_start 初始化失败");
        return NULL;
    }

    esp_err_t ret = bsp_display_backlight_on();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "开启屏幕背光失败: %s", esp_err_to_name(ret));
    }

    ESP_LOGI(TAG, "AMOLED 显示与触摸就绪 (%dx%d)", BSP_LCD_H_RES, BSP_LCD_V_RES);
    return disp;
}

bool board_display_lock(int32_t timeout_ms)
{
    /*
     * 规避 waveshare/esp32_s3_touch_amoled_2_16 v2.0.1 中 bsp_display_lock() 的返回值陷阱：
     * 官方 BSP 直接将 esp_lv_adapter_lock() 返回的 esp_err_t (ESP_OK==0) 当作 bool 返回，
     * 导致成功时返回 false。此处直接调用 esp_lv_adapter_lock 并显式判断 ESP_OK。
     */
    return esp_lv_adapter_lock(timeout_ms) == ESP_OK;
}

void board_display_unlock(void)
{
    esp_lv_adapter_unlock();
}

esp_err_t board_display_set_brightness(int brightness_percent)
{
    int clamped = clamp_percent(brightness_percent, 0, 100);
    return bsp_display_brightness_set(clamped);
}

int board_display_get_brightness(void)
{
    return bsp_display_brightness_get();
}

esp_err_t board_display_enter_off(void)
{
    esp_err_t ret = bsp_display_brightness_set(0);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "息屏关闭亮度失败: %s", esp_err_to_name(ret));
    }

    esp_err_t pause_ret = esp_lv_adapter_pause(200);
    if (pause_ret != ESP_OK) {
        ESP_LOGW(TAG, "暂停 LVGL 任务失败: %s", esp_err_to_name(pause_ret));
        return pause_ret;
    }
    return ESP_OK;
}

esp_err_t board_display_exit_off(int restore_brightness_percent)
{
    esp_err_t resume_ret = esp_lv_adapter_resume();
    if (resume_ret != ESP_OK) {
        ESP_LOGW(TAG, "恢复 LVGL 任务失败: %s", esp_err_to_name(resume_ret));
    }

    int target = clamp_percent(restore_brightness_percent, 10, 100);
    esp_err_t br_ret = bsp_display_brightness_set(target);
    if (br_ret != ESP_OK) {
        ESP_LOGW(TAG, "恢复屏幕亮度失败: %s", esp_err_to_name(br_ret));
        return br_ret;
    }
    return resume_ret;
}
