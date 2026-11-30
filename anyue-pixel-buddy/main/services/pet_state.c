/*
 * 数字宠物状态机
 *
 * 职责边界：
 *  - 只负责「现在该播哪个动画」与心情/等级/互动次数的累积，不涉及任何 LVGL 对象。
 *  - NVS 写入由独立低优先级任务完成，避免在 UI 任务里做可能数十毫秒的 flash 提交。
 *  - 写入按脏标记 + 最小间隔合并，不会每帧写 Flash。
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

#define NVS_NS          "pet"
#define KEY_COUNT       "count"
#define KEY_MOOD        "mood"
#define KEY_LEVEL       "level"

#define TAP_HOLD_US         (1200LL * 1000LL)
#define SWIPE_HOLD_US       (2000LL * 1000LL)
#define SHAKE_HOLD_US       (1200LL * 1000LL)
#define WAKEUP_HOLD_US      (2300LL * 1000LL)
#define BLINK_HOLD_US       (1800LL * 1000LL)

#define SLEEP_AFTER_US      (90LL * 1000LL * 1000LL)
#define BLINK_MIN_US        (4LL * 1000LL * 1000LL)
#define BLINK_MAX_US        (9LL * 1000LL * 1000LL)
#define SAVE_MIN_INTERVAL_US (30LL * 1000LL * 1000LL)
#define MOOD_DECAY_US       (10LL * 60LL * 1000LL * 1000LL)

#define LOW_BATTERY_PCT     15
#define MOOD_DEFAULT        60U
#define MOOD_MIN            20U
#define MOOD_GAIN_TAP       3U
#define MOOD_GAIN_SWIPE     1U
#define MOOD_GAIN_SHAKE     2U

typedef enum {
    REACT_NONE = 0,
    REACT_TAP,
    REACT_SWIPE,
    REACT_SHAKE,
    REACT_WAKEUP,
} reaction_t;

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_nvs_lock;
static TaskHandle_t s_save_task;

static uint32_t s_interactions;
static uint8_t s_mood = MOOD_DEFAULT;
static uint8_t s_level = 1U;
static bool s_dirty;
static bool s_sleeping;

static reaction_t s_reaction;
static int64_t s_reaction_until_us;
static int64_t s_blink_until_us;
static int64_t s_next_blink_us;
static int64_t s_last_activity_us;
static int64_t s_last_decay_us;
static int64_t s_last_save_us;

static pet_anim_id_t s_anim = PET_ANIM_IDLE;
static uint32_t s_seq;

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

static uint32_t random_ms_between(int64_t min_us, int64_t max_us)
{
    uint32_t span = (uint32_t)((max_us - min_us) / 1000LL);
    return (uint32_t)(min_us / 1000LL) + (esp_random() % (span + 1U));
}

static pet_anim_id_t anim_for_reaction(reaction_t reaction)
{
    switch (reaction) {
    case REACT_TAP:    return PET_ANIM_HAPPY;
    case REACT_SWIPE:  return PET_ANIM_CURIOUS;
    case REACT_SHAKE:  return PET_ANIM_SURPRISED;
    case REACT_WAKEUP: return PET_ANIM_WAKE_UP;
    default:           return PET_ANIM_IDLE;
    }
}

static void recompute_level(void)
{
    uint32_t level = 1U + s_interactions / PET_INTERACTIONS_PER_LEVEL;
    if (level > PET_LEVEL_MAX) {
        level = PET_LEVEL_MAX;
    }
    s_level = (uint8_t)level;
}

static void bump_mood(uint8_t gain)
{
    uint32_t next = (uint32_t)s_mood + gain;
    s_mood = (next > PET_MOOD_MAX) ? (uint8_t)PET_MOOD_MAX : (uint8_t)next;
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
    if (!s_dirty) {
        unlock();
        if (s_nvs_lock != NULL) {
            xSemaphoreGive(s_nvs_lock);
        }
        return ESP_OK;
    }
    count = s_interactions;
    mood = s_mood;
    level = s_level;
    s_dirty = false;
    unlock();

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "打开 NVS 失败: %s", esp_err_to_name(err));
        lock();
        s_dirty = true;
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
        ESP_LOGW(TAG, "写入宠物状态失败: %s", esp_err_to_name(err));
        lock();
        s_dirty = true;
        unlock();
        if (s_nvs_lock != NULL) {
            xSemaphoreGive(s_nvs_lock);
        }
        return err;
    }

    lock();
    s_last_save_us = esp_timer_get_time();
    unlock();

    if (s_nvs_lock != NULL) {
        xSemaphoreGive(s_nvs_lock);
    }

    ESP_LOGD(TAG, "宠物状态已保存：互动=%u 心情=%u 等级=%u",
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

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        uint32_t count = 0;
        uint8_t mood = MOOD_DEFAULT;
        uint8_t level = 1U;
        (void)nvs_get_u32(handle, KEY_COUNT, &count);
        (void)nvs_get_u8(handle, KEY_MOOD, &mood);
        (void)nvs_get_u8(handle, KEY_LEVEL, &level);
        nvs_close(handle);

        s_interactions = count;
        s_mood = (mood > PET_MOOD_MAX) ? (uint8_t)PET_MOOD_MAX : mood;
        s_level = level;
        recompute_level();
    } else {
        s_interactions = 0;
        s_mood = MOOD_DEFAULT;
        s_level = 1U;
        s_dirty = true;
    }

    if (xTaskCreate(save_task, "pet_save", 3072, NULL, 2, &s_save_task) != pdPASS) {
        ESP_LOGW(TAG, "创建宠物持久化任务失败，改为同步写入");
        s_save_task = NULL;
    }

    int64_t now = esp_timer_get_time();
    s_last_activity_us = now;
    s_last_decay_us = now;
    s_last_save_us = now;
    s_next_blink_us = now + (int64_t)random_ms_between(BLINK_MIN_US, BLINK_MAX_US) * 1000LL;

    ESP_LOGI(TAG, "宠物状态就绪：互动=%u 心情=%u 等级=%u",
             (unsigned)s_interactions, (unsigned)s_mood, (unsigned)s_level);

    if (s_dirty) {
        request_save();
    }
    return ESP_OK;
}

void pet_state_tick(int battery_pct, bool charging)
{
    int64_t now = esp_timer_get_time();
    pet_anim_id_t anim;

    lock();

    /* 1. 反应动画到期回落 */
    if (s_reaction != REACT_NONE && now >= s_reaction_until_us) {
        s_reaction = REACT_NONE;
    }

    /* 2. 久无互动进入睡眠 */
    if (s_reaction == REACT_NONE && !s_sleeping &&
        (now - s_last_activity_us) >= SLEEP_AFTER_US) {
        s_sleeping = true;
        ESP_LOGI(TAG, "长时间无互动，进入睡眠");
    }

    /* 3. 心情随长时间无互动缓慢衰减 */
    if ((now - s_last_decay_us) >= MOOD_DECAY_US) {
        s_last_decay_us = now;
        if (s_mood > MOOD_MIN) {
            s_mood--;
            s_dirty = true;
        }
    }

    /* 4. 选择当前动画：反应 > 低电量 > 睡眠 > 待机（含随机眨眼） */
    bool low_battery = (battery_pct >= 0) && (battery_pct < LOW_BATTERY_PCT) && !charging;

    if (s_reaction != REACT_NONE) {
        anim = anim_for_reaction(s_reaction);
    } else if (low_battery) {
        anim = PET_ANIM_LOW_BATTERY;
    } else if (s_sleeping) {
        anim = PET_ANIM_SLEEPY;
    } else if (now < s_blink_until_us) {
        anim = PET_ANIM_BLINK;
    } else if (now >= s_next_blink_us) {
        s_blink_until_us = now + BLINK_HOLD_US;
        s_next_blink_us = now + (int64_t)random_ms_between(BLINK_MIN_US, BLINK_MAX_US) * 1000LL;
        anim = PET_ANIM_BLINK;
    } else {
        anim = PET_ANIM_IDLE;
    }

    if (anim != s_anim) {
        s_anim = anim;
        s_seq++;
    }

    /* 5. 到期则触发异步持久化（在锁内判定，避免并发读脏标记） */
    bool need_save = s_dirty && ((now - s_last_save_us) >= SAVE_MIN_INTERVAL_US);

    unlock();

    if (need_save) {
        request_save();
    }
}

static void enter_reaction(reaction_t reaction, int64_t hold_us, bool wake)
{
    int64_t now = esp_timer_get_time();

    lock();
    s_last_activity_us = now;
    s_last_decay_us = now;

    if (wake && s_sleeping) {
        s_sleeping = false;
        s_reaction = REACT_WAKEUP;
        s_reaction_until_us = now + WAKEUP_HOLD_US;
    } else {
        s_reaction = reaction;
        s_reaction_until_us = now + hold_us;
    }

    /* 立即切换动画，避免等待下一次 tick 造成触感延迟；并强制从头播放 */
    s_anim = anim_for_reaction(s_reaction);
    s_seq++;
    unlock();
}

void pet_state_on_tap(void)
{
    lock();
    s_interactions++;
    bump_mood(MOOD_GAIN_TAP);
    s_dirty = true;
    recompute_level();
    unlock();

    enter_reaction(REACT_TAP, TAP_HOLD_US, true);
}

void pet_state_on_swipe(void)
{
    lock();
    s_interactions++;
    bump_mood(MOOD_GAIN_SWIPE);
    s_dirty = true;
    recompute_level();
    unlock();

    enter_reaction(REACT_SWIPE, SWIPE_HOLD_US, true);
}

void pet_state_on_shake(void)
{
    lock();
    s_interactions++;
    bump_mood(MOOD_GAIN_SHAKE);
    s_dirty = true;
    recompute_level();
    unlock();

    enter_reaction(REACT_SHAKE, SHAKE_HOLD_US, true);
}

void pet_state_get(pet_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }

    lock();
    out->anim = s_anim;
    out->seq = s_seq;
    out->mood = s_mood;
    out->level = s_level;
    out->interactions = s_interactions;
    out->dirty = s_dirty;
    unlock();
}

esp_err_t pet_state_flush(void)
{
    return save_now();
}
