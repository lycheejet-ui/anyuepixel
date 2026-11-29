#include "board_keys.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "board_keys";

#define USER_KEY_GPIO           GPIO_NUM_18
#define USER_KEY_DEBOUNCE_US    (50 * 1000LL)

static bool s_keys_ready = false;
static int s_last_level = 1;
static int64_t s_last_press_us = 0;

esp_err_t board_keys_init(void)
{
    if (s_keys_ready) {
        return ESP_OK;
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << USER_KEY_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "配置 GPIO18 用户按键失败: %s", esp_err_to_name(ret));
        return ret;
    }

    s_last_level = gpio_get_level(USER_KEY_GPIO);
    s_keys_ready = true;
    ESP_LOGI(TAG, "用户按键 GPIO18 就绪 (初始电平=%d)", s_last_level);
    return ESP_OK;
}

bool board_keys_poll_user_press(void)
{
    if (!s_keys_ready) {
        return false;
    }

    int level = gpio_get_level(USER_KEY_GPIO);
    bool triggered = false;
    if (s_last_level == 1 && level == 0) {
        int64_t now_us = esp_timer_get_time();
        if (s_last_press_us == 0 || (now_us - s_last_press_us) >= USER_KEY_DEBOUNCE_US) {
            s_last_press_us = now_us;
            triggered = true;
        }
    }
    s_last_level = level;
    return triggered;
}
