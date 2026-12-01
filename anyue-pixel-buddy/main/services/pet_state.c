/*
 * 笑虾虾吉祥物状态服务（NVS 持久化 + 线程安全封装）
 *
 * 职责边界：
 *  - 状态转移由纯 C 的 mascot_logic 模块完成，本文件只负责并发锁、随机眨眼采样与异步 NVS 持久化。
 *  - 保留原有 pet_state_* 接口与 NVS "pet" 命名空间，确保 power_manager 关机落盘路径兼容。
 *  - NVS 写入按脏标记 + 30 秒最小间隔合并，不会每帧写 Flash。
 */

#include "pet_state.h"

#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "pet_state";

#define NVS_NS      "pet"
#define KEY_COUNT   "count"
#define KEY_MOOD    "mood"
#define KEY_LEVEL   "level"

#define BLINK_MIN_US (4LL * 1000LL * 1000LL)
#define BLINK_MAX_US (9LL * 1000LL * 1000LL)

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_nvs_lock;
static TaskHandle_t s_save_task;
static mascot_fsm_t s_fsm;
static bool s_sleeping_logged;

static void lock(void)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

static int64_t random_blink_delay_us(void)
{
    uint32_t span_ms = (uint32_t)((BLINK_MAX_US - BLINK_MIN_US) / 1000LL);
    uint32_t delay_ms = (uint32_t)(BLINK_MIN_US / 1000LL) + (esp_random() % (span_ms + 1U));
    return (int64_t)delay_ms * 1000LL;
}

static pet_anim_id_t legacy_anim_for_state(mascot_state_t state)
{
    switch (state) {
    case MASCOT_STATE_BLINK:       return PET_ANIM_BLINK;
    case MASCOT_STATE_HAPPY:       return PET_ANIM_HAPPY;
    case MASCOT_STATE_CURIOUS:     return PET_ANIM_CURIOUS;
    case MASCOT_STATE_SURPRISED:   return PET_ANIM_SURPRISED;
    case MASCOT_STATE_SLEEPY:      return PET_ANIM_SLEEPY;
    case MASCOT_STATE_WAKE_UP:     return PET_ANIM_WAKE_UP;
    case MASCOT_STATE_LOW_BATTERY: return PET_ANIM_LOW_BATTERY;
    case MASCOT_STATE_IDLE:
    default:                       return PET_ANIM_IDLE;
    }
}

/* ------------------------------------------------------------------ */
/* 持久化                                                              */
/* ------------------------------------------------------------------ */

static esp_err_t save_now(void)
{
    uint32_t count;
    uint8_t mood;
    uint8_t level;

    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_nvs_lock != NULL) {
        xSemaphoreTake(s_nvs_lock, portMAX_DELAY);
    }

    lock();
    if (!s_fsm.dirty) {
        unlock();
        if (s_nvs_lock != NULL) {
            xSemaphoreGive(s_nvs_lock);
        }
        return ESP_OK;
    }
    count = s_fsm.interactions;
    mood = s_fsm.mood;
    level = s_fsm.level;
    s_fsm.dirty = false;
    unlock();

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "打开 NVS 失败: %s", esp_err_to_name(err));
        lock();
        s_fsm.dirty = true;
        unlock();
        if (s_nvs_lock != NULL) {
            xSemaphoreGive(s_nvs_lock);
        }
        return err;
    }

    err = nvs_set_u32(handle, KEY_COUNT, count);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, KEY_MOOD, mood);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, KEY_LEVEL, level);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "写入吉祥物状态失败: %s", esp_err_to_name(err));
        lock();
        s_fsm.dirty = true;
        unlock();
        if (s_nvs_lock != NULL) {
            xSemaphoreGive(s_nvs_lock);
        }
        return err;
    }

    lock();
    mascot_fsm_mark_saved(&s_fsm, esp_timer_get_time());
    unlock();

    if (s_nvs_lock != NULL) {
        xSemaphoreGive(s_nvs_lock);
    }

    ESP_LOGD(TAG, "吉祥物状态已保存：互动=%u 心情=%u 等级=%u",
             (unsigned)count, (unsigned)mood, (unsigned)level);
    return ESP_OK;
}

static void save_task(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        (void)save_now();
    }
}

static void request_save(void)
{
    if (s_save_task != NULL) {
        xTaskNotifyGive(s_save_task);
    }
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

esp_err_t pet_state_init(void)
{
    if (s_lock != NULL) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_nvs_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL || s_nvs_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    uint32_t count = 0;
    uint8_t mood = MASCOT_MOOD_DEFAULT;
    uint8_t level = 1U;
    bool need_initial_save = false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        (void)nvs_get_u32(handle, KEY_COUNT, &count);
        (void)nvs_get_u8(handle, KEY_MOOD, &mood);
        (void)nvs_get_u8(handle, KEY_LEVEL, &level);
        nvs_close(handle);
    } else {
        need_initial_save = true;
    }

    mascot_fsm_init(&s_fsm,
                    esp_timer_get_time(),
                    count,
                    mood,
                    level,
                    random_blink_delay_us());
    if (need_initial_save) {
        s_fsm.dirty = true;
    }
    s_sleeping_logged = false;

    if (xTaskCreate(save_task, "pet_save", 3072, NULL, 2, &s_save_task) != pdPASS) {
        ESP_LOGW(TAG, "创建吉祥物持久化任务失败，改为仅关机落盘");
        s_save_task = NULL;
    }

    ESP_LOGI(TAG, "笑虾虾状态就绪：互动=%u 心情=%u 等级=%u",
             (unsigned)s_fsm.interactions, (unsigned)s_fsm.mood, (unsigned)s_fsm.level);

    if (s_fsm.dirty) {
        request_save();
    }
    return ESP_OK;
}

void pet_state_tick(int battery_pct, bool charging)
{
    int64_t now = esp_timer_get_time();

    lock();
    bool need_save = mascot_fsm_tick(&s_fsm, now, battery_pct, charging, random_blink_delay_us());
    bool sleeping = s_fsm.sleeping;
    if (sleeping && !s_sleeping_logged) {
        s_sleeping_logged = true;
        ESP_LOGI(TAG, "长时间无互动，笑虾虾进入小憩");
    } else if (!sleeping) {
        s_sleeping_logged = false;
    }
    unlock();

    if (need_save) {
        request_save();
    }
}

void pet_state_on_tap(void)
{
    int64_t now = esp_timer_get_time();
    lock();
    mascot_fsm_on_tap(&s_fsm, now);
    s_sleeping_logged = false;
    unlock();
}

void pet_state_on_swipe(void)
{
    int64_t now = esp_timer_get_time();
    lock();
    mascot_fsm_on_curious(&s_fsm, now);
    s_sleeping_logged = false;
    unlock();
}

void pet_state_on_shake(void)
{
    int64_t now = esp_timer_get_time();
    lock();
    mascot_fsm_on_shake(&s_fsm, now);
    s_sleeping_logged = false;
    unlock();
}

void pet_state_get(pet_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }

    lock();
    out->mascot_state = s_fsm.state;
    out->anim = legacy_anim_for_state(s_fsm.state);
    out->seq = s_fsm.seq;
    out->bubble = s_fsm.bubble;
    out->bubble_seq = s_fsm.bubble_seq;
    out->mood = s_fsm.mood;
    out->level = s_fsm.level;
    out->interactions = s_fsm.interactions;
    out->dirty = s_fsm.dirty;
    unlock();
}

esp_err_t pet_state_flush(void)
{
    return save_now();
}
