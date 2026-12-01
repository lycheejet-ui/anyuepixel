#include "power_manager.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "board_audio.h"
#include "board_display.h"
#include "board_keys.h"
#include "board_pmu.h"
#include "pet_state.h"
#include "settings_store.h"
#include "ui_splash.h"

static const char *TAG = "power_manager";

#define PWR_TASK_PERIOD_MS          150U
#define PWR_PMU_POLL_DIVIDER        13U   /* 13 * 150ms ≈ 1.95s 读取一次遥测 */
#define RUNTIME_MIN_ELAPSED_US      (10LL * 60LL * 1000000LL) /* 至少观察 10 分钟 */
#define RUNTIME_MIN_SOC_DROP        2
#define RUNTIME_MAX_MINUTES         (48U * 60U)
#define SHUTDOWN_ANIM_WAIT_MS       4500U  /* 关机动画 3.9 s + 600 ms 余量 */
#define SHUTDOWN_LOCK_TIMEOUT_MS    500U
#define SHUTDOWN_ROLLBACK_LOCK_MS   2000U
#define SHUTDOWN_VERIFY_MS          3000U  /* 下发断电后仍存活则认为未生效 */

static SemaphoreHandle_t s_pwr_mutex = NULL;
static SemaphoreHandle_t s_shutdown_done_sem = NULL;
static bool s_started = false;
static power_state_t s_state = POWER_STATE_ACTIVE;
static board_pmu_status_t s_pmu_status = { .soc_percent = -1 };
static app_settings_t s_settings = {
    .brightness = SETTINGS_DEFAULT_BRIGHTNESS,
    .volume = SETTINGS_DEFAULT_VOLUME,
    .muted = SETTINGS_DEFAULT_MUTED,
    .screen_timeout_sec = SETTINGS_DEFAULT_TIMEOUT_SEC,
};
static int64_t s_last_activity_us = 0;
static bool s_timeout_inhibited = false;
static bool s_shutting_down = false;
static volatile bool s_toggle_requested = false;
static volatile bool s_force_off_requested = false;
static volatile bool s_shutdown_requested = false;

/**
 * 关机流程的“关机前状态快照”。
 *
 * 关机失败时必须按快照精确还原，而不是无条件取消静音或清除超时抑制，
 * 否则会覆盖用户原本的设置。
 */
typedef struct {
    bool muted;
    bool timeout_inhibited;
    power_state_t state;
} shutdown_ctx_t;

static shutdown_ctx_t s_shutdown_ctx = { .state = POWER_STATE_ACTIVE };

/* 剩余续航平滑估算器状态 */
typedef struct {
    bool initialized;
    bool prev_charging;
    bool prev_vbus_in;
    int baseline_soc;
    int64_t baseline_us;
    int last_soc;
    int64_t last_us;
    float ema_soc_per_hour;
    bool has_rate;
    power_runtime_state_t state;
    uint32_t est_minutes;
} runtime_estimator_t;

static runtime_estimator_t s_est = { .state = POWER_RUNTIME_ESTIMATING };

static void reset_estimator(runtime_estimator_t *est, const board_pmu_status_t *pmu, int64_t now_us)
{
    est->initialized = true;
    est->prev_charging = pmu->charging;
    est->prev_vbus_in = pmu->vbus_in;
    est->baseline_soc = pmu->soc_percent;
    est->baseline_us = now_us;
    est->last_soc = pmu->soc_percent;
    est->last_us = now_us;
    est->ema_soc_per_hour = 0.0f;
    est->has_rate = false;
    est->est_minutes = 0;
    est->state = pmu->charging ? POWER_RUNTIME_CHARGING : POWER_RUNTIME_ESTIMATING;
}

static void update_estimator(runtime_estimator_t *est, const board_pmu_status_t *pmu, int64_t now_us)
{
    if (!pmu->ready || !pmu->batt_connected || pmu->soc_percent < 0) {
        est->initialized = false;
        est->has_rate = false;
        est->est_minutes = 0;
        est->state = POWER_RUNTIME_ESTIMATING;
        return;
    }

    if (!est->initialized ||
        est->prev_charging != pmu->charging ||
        est->prev_vbus_in != pmu->vbus_in ||
        pmu->soc_percent > est->last_soc + 1) {
        reset_estimator(est, pmu, now_us);
        return;
    }

    if (pmu->charging) {
        est->state = POWER_RUNTIME_CHARGING;
        est->est_minutes = 0;
        est->last_soc = pmu->soc_percent;
        est->last_us = now_us;
        return;
    }

    // 放电阶段：累计足够的时间窗口与 SOC 下降量后才输出平滑估算
    if (pmu->soc_percent < est->last_soc && now_us > est->last_us) {
        float dt_hours = (float)(now_us - est->last_us) / 3600000000.0f;
        if (dt_hours > 0.0005f) {
            float inst_rate = (float)(est->last_soc - pmu->soc_percent) / dt_hours;
            if (inst_rate >= 0.5f && inst_rate <= 200.0f) {
                est->ema_soc_per_hour = est->has_rate
                    ? (0.3f * inst_rate + 0.7f * est->ema_soc_per_hour)
                    : inst_rate;
                est->has_rate = true;
            }
        }
        est->last_soc = pmu->soc_percent;
        est->last_us = now_us;
    }

    int64_t elapsed_us = now_us - est->baseline_us;
    int total_drop = est->baseline_soc - pmu->soc_percent;
    if (elapsed_us >= RUNTIME_MIN_ELAPSED_US && total_drop >= RUNTIME_MIN_SOC_DROP &&
        est->has_rate && est->ema_soc_per_hour >= 0.5f) {
        float rem_hours = (float)pmu->soc_percent / est->ema_soc_per_hour;
        uint32_t mins = (uint32_t)(rem_hours * 60.0f + 0.5f);
        if (mins > RUNTIME_MAX_MINUTES) {
            mins = RUNTIME_MAX_MINUTES;
        }
        est->est_minutes = mins;
        est->state = POWER_RUNTIME_VALID;
    } else {
        est->est_minutes = 0;
        est->state = POWER_RUNTIME_ESTIMATING;
    }
}

static void transition_to_display_off(void)
{
    uint8_t cur_state;
    xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    cur_state = s_state;
    if (cur_state == POWER_STATE_DISPLAY_OFF) {
        xSemaphoreGive(s_pwr_mutex);
        return;
    }
    s_state = POWER_STATE_DISPLAY_OFF;
    xSemaphoreGive(s_pwr_mutex);

    ESP_LOGI(TAG, "进入 DISPLAY_OFF 状态（保留 RTC 与电源键轮询）");
    board_audio_set_mute(true);
    board_display_enter_off();
}

static void transition_to_active(void)
{
    uint8_t restore_brightness;
    bool restore_muted;

    xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    if (s_state == POWER_STATE_ACTIVE) {
        xSemaphoreGive(s_pwr_mutex);
        return;
    }
    s_state = POWER_STATE_ACTIVE;
    s_last_activity_us = esp_timer_get_time();
    restore_brightness = s_settings.brightness;
    restore_muted = s_settings.muted;
    xSemaphoreGive(s_pwr_mutex);

    ESP_LOGI(TAG, "恢复 ACTIVE 状态（亮度=%u%%, 静音=%d）",
             (unsigned)restore_brightness, restore_muted ? 1 : 0);
    board_display_exit_off((int)restore_brightness);
    board_audio_set_mute(restore_muted);
}

static void on_shutdown_anim_done(void *arg)
{
    (void)arg;
    if (s_shutdown_done_sem != NULL) {
        xSemaphoreGive(s_shutdown_done_sem);
    }
}

/**
 * @brief 关机失败后的完整回滚
 *
 * 依次完成：清理 splash 遮罩 → 还原音频静音 → 还原超时抑制并重新开始息屏计时
 * → 复位关机标志 → 恢复显示亮度。执行完毕后电源管理任务恢复正常轮询，
 * 用户可以再次发起关机。
 *
 * @param anim_played 是否已经播放过关机动画（决定是否需要清理 splash 对象）
 */
static void shutdown_rollback(bool anim_played)
{
    ESP_LOGE(TAG, "开始回滚关机流程（动画已播放=%d）", anim_played ? 1 : 0);

    if (anim_played) {
        // 删除黑色遮罩与舞台对象，否则界面会停留在黑屏
        if (board_display_lock(SHUTDOWN_ROLLBACK_LOCK_MS)) {
            ui_splash_abort();
            board_display_unlock();
        } else {
            ESP_LOGE(TAG, "回滚时获取 LVGL 锁失败，改为直接关闭显示避免黑屏残留");
            board_display_enter_off();
        }
    }

    // 按快照还原静音状态，而不是无条件取消静音
    if (board_audio_is_ready()) {
        board_audio_set_mute(s_shutdown_ctx.muted);
    }

    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        s_timeout_inhibited = s_shutdown_ctx.timeout_inhibited;
        s_last_activity_us = esp_timer_get_time();   // 重新开始息屏计时
        s_state = POWER_STATE_ACTIVE;
        s_shutting_down = false;
        s_shutdown_requested = false;
        s_toggle_requested = false;
        s_force_off_requested = false;
        xSemaphoreGive(s_pwr_mutex);
    } else {
        s_shutting_down = false;
    }

    // 确保显示与触摸可用（亮度恢复为当前设置）
    board_display_set_brightness((int)s_settings.brightness);

    ESP_LOGW(TAG, "关机回滚完成，系统恢复正常运行（静音=%d，超时抑制=%d）",
             s_shutdown_ctx.muted ? 1 : 0, s_shutdown_ctx.timeout_inhibited ? 1 : 0);
}

static void perform_graceful_shutdown(void)
{
    if (s_shutting_down) {
        return;
    }

    // 1. 记录关机前状态，供失败回滚精确还原
    xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    s_shutdown_ctx.muted = s_settings.muted;
    s_shutdown_ctx.timeout_inhibited = s_timeout_inhibited;
    s_shutdown_ctx.state = s_state;
    s_shutting_down = true;
    s_shutdown_requested = false;
    s_toggle_requested = false;
    s_force_off_requested = false;
    xSemaphoreGive(s_pwr_mutex);

    ESP_LOGI(TAG, "开始关机流程：播放品牌渐隐画面并断电");

    // 2. 准备阶段：抑制息屏、静音音频
    power_manager_set_timeout_inhibited(true);
    if (board_audio_is_ready()) {
        board_audio_set_mute(true);
    }

    // 3. 若当前处于息屏状态，先唤醒显示以便用户看到关机动画
    if (s_shutdown_ctx.state == POWER_STATE_DISPLAY_OFF) {
        transition_to_active();
    }

    if (s_shutdown_done_sem != NULL) {
        (void)xSemaphoreTake(s_shutdown_done_sem, 0);
    }

    // 4. 播放关机动画，动画完成后由信号量通知，不阻塞 LVGL 任务
    bool anim_played = false;
    if (board_display_lock(SHUTDOWN_LOCK_TIMEOUT_MS)) {
        ui_splash_play_shutdown(on_shutdown_anim_done, NULL);
        board_display_unlock();
        anim_played = true;

        if (s_shutdown_done_sem != NULL) {
            if (xSemaphoreTake(s_shutdown_done_sem, pdMS_TO_TICKS(SHUTDOWN_ANIM_WAIT_MS)) != pdTRUE) {
                ESP_LOGW(TAG, "等待关机动画完成超时，继续执行断电");
            }
        }
    } else {
        ESP_LOGW(TAG, "获取 LVGL 锁失败，跳过关机动画直接断电");
    }

    // 5. 关机前落盘宠物待写状态，随后尝试 PMU 断电
    esp_err_t pet_ret = pet_state_flush();
    if (pet_ret != ESP_OK) {
        ESP_LOGW(TAG, "关机前落盘宠物状态失败: %s", esp_err_to_name(pet_ret));
    }

    board_display_set_brightness(0);
    esp_err_t ret = board_pmu_shutdown();

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "PMU 关机指令失败: %s", esp_err_to_name(ret));
        shutdown_rollback(anim_played);
        return;
    }

    // 6. 成功：释放舞台对象，仅保留纯黑底板，避免断电前主界面闪出
    if (anim_played && board_display_lock(SHUTDOWN_LOCK_TIMEOUT_MS)) {
        ui_splash_shutdown_settle();
        board_display_unlock();
    }
    ESP_LOGI(TAG, "PMU 关机指令已下发");

    // 7. 正常情况下电源会立即切断，以下代码不会被执行。
    //    若仍能运行到此处，说明 PMU 未能真正断电（例如 VBUS 供电时拒绝关机），
    //    必须回滚，避免停留在黑屏且按键无响应的状态。
    vTaskDelay(pdMS_TO_TICKS(SHUTDOWN_VERIFY_MS));
    ESP_LOGE(TAG, "PMU 关机指令未生效（可能由 VBUS 供电），执行回滚");
    shutdown_rollback(anim_played);
}

static void power_manager_task(void *arg)
{
    (void)arg;
    uint32_t poll_tick = 0;

    while (1) {
        if (s_shutting_down) {
            vTaskDelay(pdMS_TO_TICKS(PWR_TASK_PERIOD_MS));
            continue;
        }

        // 1. 轮询 AXP2101 PWRON 按键事件与 GPIO18 备用物理键
        board_pmu_key_event_t pmu_key = board_pmu_poll_key_event();
        bool gpio18_pressed = board_keys_poll_user_press();

        if (pmu_key == BOARD_PMU_KEY_LONG_PRESS || s_shutdown_requested) {
            ESP_LOGW(TAG, "触发系统关机 (PWR长按=%d, 软件请求=%d)",
                     pmu_key == BOARD_PMU_KEY_LONG_PRESS ? 1 : 0,
                     s_shutdown_requested ? 1 : 0);
            perform_graceful_shutdown();
            vTaskDelay(pdMS_TO_TICKS(PWR_TASK_PERIOD_MS));
            continue;
        }

        if (pmu_key == BOARD_PMU_KEY_SHORT_PRESS || gpio18_pressed || s_toggle_requested) {
            s_toggle_requested = false;
            s_force_off_requested = false;
            ESP_LOGI(TAG, "触发显示切换 (PWR短按=%d, GPIO18=%d)",
                     pmu_key == BOARD_PMU_KEY_SHORT_PRESS ? 1 : 0, gpio18_pressed ? 1 : 0);

            xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
            power_state_t cur = s_state;
            xSemaphoreGive(s_pwr_mutex);

            if (cur == POWER_STATE_ACTIVE) {
                transition_to_display_off();
            } else {
                transition_to_active();
            }
        } else if (s_force_off_requested) {
            s_force_off_requested = false;
            transition_to_display_off();
        }

        // 2. 低频采样 PMU 电量与电压并更新平滑续航估算器
        if ((poll_tick % PWR_PMU_POLL_DIVIDER) == 0U && board_pmu_is_ready()) {
            board_pmu_status_t status = {0};
            if (board_pmu_read_status(&status) == ESP_OK) {
                int64_t now_us = esp_timer_get_time();
                xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
                s_pmu_status = status;
                update_estimator(&s_est, &status, now_us);
                xSemaphoreGive(s_pwr_mutex);
            }
        }
        poll_tick++;

        // 3. 检查自动息屏超时（仅在 ACTIVE 且未挂起时生效）
        bool should_sleep = false;
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        if (s_state == POWER_STATE_ACTIVE && !s_timeout_inhibited) {
            int64_t timeout_us = (int64_t)s_settings.screen_timeout_sec * 1000000LL;
            if ((esp_timer_get_time() - s_last_activity_us) >= timeout_us) {
                should_sleep = true;
            }
        }
        xSemaphoreGive(s_pwr_mutex);

        if (should_sleep) {
            ESP_LOGI(TAG, "无操作达到 %us，自动进入 DISPLAY_OFF", (unsigned)s_settings.screen_timeout_sec);
            transition_to_display_off();
        }

        vTaskDelay(pdMS_TO_TICKS(PWR_TASK_PERIOD_MS));
    }
}

esp_err_t power_manager_init(void)
{
    if (s_started) {
        return ESP_OK;
    }

    if (s_pwr_mutex == NULL) {
        s_pwr_mutex = xSemaphoreCreateMutex();
        if (s_pwr_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    if (s_shutdown_done_sem == NULL) {
        s_shutdown_done_sem = xSemaphoreCreateBinary();
        if (s_shutdown_done_sem == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    settings_store_get(&s_settings);
    s_last_activity_us = esp_timer_get_time();
    s_state = POWER_STATE_ACTIVE;

    if (board_pmu_is_ready()) {
        board_pmu_status_t init_pmu = {0};
        if (board_pmu_read_status(&init_pmu) == ESP_OK) {
            s_pmu_status = init_pmu;
            reset_estimator(&s_est, &init_pmu, s_last_activity_us);
        }
    }

    BaseType_t ok = xTaskCreate(power_manager_task, "pwr_mgr", 4096, NULL, 4, NULL);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "创建 pwr_mgr 任务失败");
        return ESP_ERR_NO_MEM;
    }

    s_started = true;
    ESP_LOGI(TAG, "共享电源管理就绪 (超时=%us, 亮度=%u%%, 音量=%u%%)",
             (unsigned)s_settings.screen_timeout_sec,
             (unsigned)s_settings.brightness,
             (unsigned)s_settings.volume);
    return ESP_OK;
}

void power_manager_get_snapshot(power_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    }
    out->state = s_state;
    out->pmu = s_pmu_status;
    out->runtime_state = s_est.state;
    out->est_minutes = s_est.est_minutes;
    out->brightness = s_settings.brightness;
    out->volume = s_settings.volume;
    out->muted = s_settings.muted;
    out->screen_timeout_sec = s_settings.screen_timeout_sec;
    if (s_pwr_mutex != NULL) {
        xSemaphoreGive(s_pwr_mutex);
    }
}

void power_manager_notify_activity(void)
{
    if (s_pwr_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    s_last_activity_us = esp_timer_get_time();
    xSemaphoreGive(s_pwr_mutex);
}

void power_manager_set_timeout_inhibited(bool inhibited)
{
    if (s_pwr_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
    s_timeout_inhibited = inhibited;
    if (!inhibited) {
        s_last_activity_us = esp_timer_get_time();
    }
    xSemaphoreGive(s_pwr_mutex);
}

void power_manager_toggle_display(void)
{
    s_toggle_requested = true;
}

void power_manager_enter_display_off(void)
{
    s_force_off_requested = true;
}

void power_manager_request_shutdown(void)
{
    s_shutdown_requested = true;
}

esp_err_t power_manager_set_brightness(uint8_t brightness, bool persist)
{
    uint8_t clean = (brightness < 10U) ? 10U : ((brightness > 100U) ? 100U : brightness);
    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        s_settings.brightness = clean;
        s_last_activity_us = esp_timer_get_time();
        power_state_t cur_state = s_state;
        xSemaphoreGive(s_pwr_mutex);

        if (cur_state == POWER_STATE_ACTIVE) {
            board_display_set_brightness((int)clean);
        }
    } else {
        board_display_set_brightness((int)clean);
    }

    return persist ? settings_store_save_brightness(clean) : ESP_OK;
}

esp_err_t power_manager_set_volume(uint8_t volume, bool persist)
{
    uint8_t clean = (volume > 100U) ? 100U : volume;
    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        s_settings.volume = clean;
        s_last_activity_us = esp_timer_get_time();
        xSemaphoreGive(s_pwr_mutex);
    }
    if (board_audio_is_ready()) {
        board_audio_set_volume((int)clean);
    }
    return persist ? settings_store_save_volume(clean) : ESP_OK;
}

esp_err_t power_manager_set_mute(bool muted)
{
    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        s_settings.muted = muted;
        s_last_activity_us = esp_timer_get_time();
        power_state_t cur_state = s_state;
        xSemaphoreGive(s_pwr_mutex);

        if (board_audio_is_ready() && cur_state == POWER_STATE_ACTIVE) {
            board_audio_set_mute(muted);
        }
    }
    return settings_store_save_muted(muted);
}

esp_err_t power_manager_set_timeout_sec(uint16_t timeout_sec)
{
    if (!settings_store_is_valid_timeout(timeout_sec)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_pwr_mutex != NULL) {
        xSemaphoreTake(s_pwr_mutex, portMAX_DELAY);
        s_settings.screen_timeout_sec = timeout_sec;
        s_last_activity_us = esp_timer_get_time();
        xSemaphoreGive(s_pwr_mutex);
    }
    return settings_store_save_timeout_sec(timeout_sec);
}
