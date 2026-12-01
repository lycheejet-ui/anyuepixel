#pragma once

/*
 * 笑虾虾（Xiao Xia Xia）纯 C 吉祥物状态机
 *
 * 职责边界：
 *  - 纯状态机逻辑，不依赖 ESP-IDF / FreeRTOS / NVS / LVGL，可直接在主机端单元测试。
 *  - 统一驱动 6 种情绪动画状态（happy / curious / surprised / sleepy / wake-up / low-battery）
 *    与自然待机/眨眼切换、短句粤语互动气泡、90 秒久置入睡及 30 秒 NVS 节流判定。
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MASCOT_MOOD_DEFAULT            60U
#define MASCOT_MOOD_MIN                20U
#define MASCOT_MOOD_MAX                100U
#define MASCOT_INTERACTIONS_PER_LEVEL  50U
#define MASCOT_LEVEL_MAX               20U
#define MASCOT_LOW_BATTERY_PCT         15

#define MASCOT_TAP_HOLD_US             (1800LL * 1000LL)
#define MASCOT_CURIOUS_HOLD_US         (1800LL * 1000LL)
#define MASCOT_SHAKE_HOLD_US           (1600LL * 1000LL)
#define MASCOT_WAKEUP_HOLD_US          (2200LL * 1000LL)
#define MASCOT_BLINK_HOLD_US           (1350LL * 1000LL)
#define MASCOT_BUBBLE_HOLD_US          (2600LL * 1000LL)

#define MASCOT_SLEEP_AFTER_US          (90LL * 1000LL * 1000LL)
#define MASCOT_SAVE_MIN_INTERVAL_US    (30LL * 1000LL * 1000LL)
#define MASCOT_MOOD_DECAY_US           (10LL * 60LL * 1000LL * 1000LL)

/* 与 xiaoxiaxia_anim_id_t 保持 1:1 顺序对齐 */
typedef enum {
    MASCOT_STATE_IDLE = 0,
    MASCOT_STATE_BLINK = 1,
    MASCOT_STATE_HAPPY = 2,
    MASCOT_STATE_CURIOUS = 3,
    MASCOT_STATE_SURPRISED = 4,
    MASCOT_STATE_SLEEPY = 5,
    MASCOT_STATE_WAKE_UP = 6,
    MASCOT_STATE_LOW_BATTERY = 7,
    MASCOT_STATE_COUNT
} mascot_state_t;

typedef enum {
    MASCOT_BUBBLE_NONE = 0,
    MASCOT_BUBBLE_HAHA,
    MASCOT_BUBBLE_MORNING,
    MASCOT_BUBBLE_WELCOME,
    MASCOT_BUBBLE_CURIOUS,
    MASCOT_BUBBLE_SURPRISED,
    MASCOT_BUBBLE_WAKE,
    MASCOT_BUBBLE_REST,
    MASCOT_BUBBLE_COUNT
} mascot_bubble_id_t;

typedef enum {
    MASCOT_REACT_NONE = 0,
    MASCOT_REACT_HAPPY,
    MASCOT_REACT_CURIOUS,
    MASCOT_REACT_SURPRISED,
    MASCOT_REACT_WAKEUP,
} mascot_reaction_t;

typedef struct {
    uint32_t interactions;
    uint8_t mood;
    uint8_t level;
    bool dirty;
    bool sleeping;
    bool low_batt_notified;

    mascot_reaction_t reaction;
    int64_t reaction_until_us;
    int64_t blink_until_us;
    int64_t next_blink_us;
    int64_t last_activity_us;
    int64_t last_decay_us;
    int64_t last_save_us;

    mascot_state_t state;
    uint32_t seq;

    mascot_bubble_id_t bubble;
    int64_t bubble_until_us;
    uint32_t bubble_seq;

    uint8_t tap_cycle;
} mascot_fsm_t;

void mascot_fsm_init(mascot_fsm_t *fsm,
                     int64_t now_us,
                     uint32_t interactions,
                     uint8_t mood,
                     uint8_t level,
                     int64_t first_blink_delay_us);

/**
 * @brief 驱动一次状态机推进；返回当前是否到达 NVS 节流保存条件
 */
bool mascot_fsm_tick(mascot_fsm_t *fsm,
                     int64_t now_us,
                     int battery_pct,
                     bool charging,
                     int64_t next_blink_delay_us);

void mascot_fsm_on_tap(mascot_fsm_t *fsm, int64_t now_us);
void mascot_fsm_on_curious(mascot_fsm_t *fsm, int64_t now_us);
void mascot_fsm_on_shake(mascot_fsm_t *fsm, int64_t now_us);
void mascot_fsm_mark_saved(mascot_fsm_t *fsm, int64_t now_us);

const char *mascot_bubble_text(mascot_bubble_id_t id);

#ifdef __cplusplus
}
#endif
