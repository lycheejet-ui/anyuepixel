/*
 * 笑虾虾（Xiao Xia Xia）纯 C 吉祥物状态机实现
 */

#include "mascot_logic.h"

#include <stddef.h>
#include <string.h>

#define MOOD_GAIN_TAP     3U
#define MOOD_GAIN_CURIOUS 1U
#define MOOD_GAIN_SHAKE   2U

static const char *const k_bubble_texts[MASCOT_BUBBLE_COUNT] = {
    [MASCOT_BUBBLE_NONE]      = "",
    [MASCOT_BUBBLE_HAHA]      = "哈哈~",
    [MASCOT_BUBBLE_MORNING]   = "早晨好",
    [MASCOT_BUBBLE_WELCOME]   = "你来啦",
    [MASCOT_BUBBLE_CURIOUS]   = "咦？",
    [MASCOT_BUBBLE_SURPRISED] = "哇！",
    [MASCOT_BUBBLE_WAKE]      = "醒来啦",
    [MASCOT_BUBBLE_REST]      = "该休息啦",
};

static mascot_state_t state_for_reaction(mascot_reaction_t reaction)
{
    switch (reaction) {
    case MASCOT_REACT_HAPPY:     return MASCOT_STATE_HAPPY;
    case MASCOT_REACT_CURIOUS:   return MASCOT_STATE_CURIOUS;
    case MASCOT_REACT_SURPRISED: return MASCOT_STATE_SURPRISED;
    case MASCOT_REACT_WAKEUP:    return MASCOT_STATE_WAKE_UP;
    default:                     return MASCOT_STATE_IDLE;
    }
}

static uint8_t compute_level(uint32_t interactions)
{
    uint32_t level = 1U + (interactions / MASCOT_INTERACTIONS_PER_LEVEL);
    if (level > MASCOT_LEVEL_MAX) {
        level = MASCOT_LEVEL_MAX;
    }
    return (uint8_t)level;
}

static void bump_mood(mascot_fsm_t *fsm, uint8_t gain)
{
    uint32_t next = (uint32_t)fsm->mood + gain;
    fsm->mood = (next > MASCOT_MOOD_MAX) ? (uint8_t)MASCOT_MOOD_MAX : (uint8_t)next;
}

static void set_bubble(mascot_fsm_t *fsm, mascot_bubble_id_t bubble, int64_t now_us)
{
    fsm->bubble = bubble;
    fsm->bubble_until_us = (bubble == MASCOT_BUBBLE_NONE) ? 0 : (now_us + MASCOT_BUBBLE_HOLD_US);
    fsm->bubble_seq++;
}

static void trigger_interaction(mascot_fsm_t *fsm,
                                int64_t now_us,
                                uint8_t mood_gain,
                                mascot_reaction_t reaction,
                                int64_t hold_us,
                                mascot_bubble_id_t bubble)
{
    if (fsm == NULL) {
        return;
    }

    fsm->interactions++;
    bump_mood(fsm, mood_gain);
    fsm->level = compute_level(fsm->interactions);
    fsm->dirty = true;

    fsm->last_activity_us = now_us;
    fsm->last_decay_us = now_us;

    if (fsm->sleeping) {
        fsm->sleeping = false;
        fsm->reaction = MASCOT_REACT_WAKEUP;
        fsm->reaction_until_us = now_us + MASCOT_WAKEUP_HOLD_US;
        set_bubble(fsm, MASCOT_BUBBLE_WAKE, now_us);
    } else {
        fsm->reaction = reaction;
        fsm->reaction_until_us = now_us + hold_us;
        set_bubble(fsm, bubble, now_us);
    }

    /* 立即切换动画并递增序号，确保交互帧零延迟响应 */
    fsm->state = state_for_reaction(fsm->reaction);
    fsm->seq++;
}

void mascot_fsm_init(mascot_fsm_t *fsm,
                     int64_t now_us,
                     uint32_t interactions,
                     uint8_t mood,
                     uint8_t level,
                     int64_t first_blink_delay_us)
{
    if (fsm == NULL) {
        return;
    }

    memset(fsm, 0, sizeof(*fsm));
    fsm->interactions = interactions;
    fsm->mood = (mood > MASCOT_MOOD_MAX) ? (uint8_t)MASCOT_MOOD_MAX : mood;
    if (fsm->mood == 0U && interactions == 0U && level <= 1U) {
        fsm->mood = MASCOT_MOOD_DEFAULT;
    }
    fsm->level = compute_level(interactions);
    (void)level;

    fsm->last_activity_us = now_us;
    fsm->last_decay_us = now_us;
    fsm->last_save_us = now_us;
    fsm->next_blink_us = now_us + ((first_blink_delay_us > 0) ? first_blink_delay_us : MASCOT_BLINK_HOLD_US);
    fsm->state = MASCOT_STATE_IDLE;
    fsm->bubble = MASCOT_BUBBLE_NONE;
}

bool mascot_fsm_tick(mascot_fsm_t *fsm,
                     int64_t now_us,
                     int battery_pct,
                     bool charging,
                     int64_t next_blink_delay_us)
{
    if (fsm == NULL) {
        return false;
    }

    if (fsm->reaction != MASCOT_REACT_NONE && now_us >= fsm->reaction_until_us) {
        fsm->reaction = MASCOT_REACT_NONE;
    }

    if (fsm->bubble != MASCOT_BUBBLE_NONE && now_us >= fsm->bubble_until_us) {
        set_bubble(fsm, MASCOT_BUBBLE_NONE, now_us);
    }

    if (fsm->reaction == MASCOT_REACT_NONE && !fsm->sleeping &&
        (now_us - fsm->last_activity_us) >= MASCOT_SLEEP_AFTER_US) {
        fsm->sleeping = true;
    }

    if ((now_us - fsm->last_decay_us) >= MASCOT_MOOD_DECAY_US) {
        fsm->last_decay_us = now_us;
        if (fsm->mood > MASCOT_MOOD_MIN) {
            fsm->mood--;
            fsm->dirty = true;
        }
    }

    bool low_battery = (battery_pct >= 0) && (battery_pct < MASCOT_LOW_BATTERY_PCT) && !charging;
    if (!low_battery) {
        fsm->low_batt_notified = false;
    }

    mascot_state_t next_state;
    if (fsm->reaction != MASCOT_REACT_NONE) {
        next_state = state_for_reaction(fsm->reaction);
    } else if (low_battery) {
        next_state = MASCOT_STATE_LOW_BATTERY;
        if (!fsm->low_batt_notified) {
            fsm->low_batt_notified = true;
            set_bubble(fsm, MASCOT_BUBBLE_REST, now_us);
        }
    } else if (fsm->sleeping) {
        next_state = MASCOT_STATE_SLEEPY;
    } else if (now_us < fsm->blink_until_us) {
        next_state = MASCOT_STATE_BLINK;
    } else if (now_us >= fsm->next_blink_us) {
        int64_t delay = (next_blink_delay_us > 0) ? next_blink_delay_us : (5LL * 1000LL * 1000LL);
        fsm->blink_until_us = now_us + MASCOT_BLINK_HOLD_US;
        fsm->next_blink_us = now_us + delay;
        next_state = MASCOT_STATE_BLINK;
    } else {
        next_state = MASCOT_STATE_IDLE;
    }

    if (next_state != fsm->state) {
        fsm->state = next_state;
        fsm->seq++;
    }

    return fsm->dirty && ((now_us - fsm->last_save_us) >= MASCOT_SAVE_MIN_INTERVAL_US);
}

void mascot_fsm_on_tap(mascot_fsm_t *fsm, int64_t now_us)
{
    if (fsm == NULL) {
        return;
    }

    mascot_reaction_t react = MASCOT_REACT_HAPPY;
    mascot_bubble_id_t bubble = MASCOT_BUBBLE_HAHA;
    int64_t hold = MASCOT_TAP_HOLD_US;

    if (!fsm->sleeping) {
        switch (fsm->tap_cycle % 4U) {
        case 0:
            react = MASCOT_REACT_HAPPY;
            bubble = MASCOT_BUBBLE_HAHA;
            break;
        case 1:
            react = MASCOT_REACT_HAPPY;
            bubble = MASCOT_BUBBLE_MORNING;
            break;
        case 2:
            react = MASCOT_REACT_HAPPY;
            bubble = MASCOT_BUBBLE_WELCOME;
            break;
        default:
            react = MASCOT_REACT_CURIOUS;
            bubble = MASCOT_BUBBLE_CURIOUS;
            hold = MASCOT_CURIOUS_HOLD_US;
            break;
        }
        fsm->tap_cycle++;
    }

    trigger_interaction(fsm, now_us, MOOD_GAIN_TAP, react, hold, bubble);
}

void mascot_fsm_on_curious(mascot_fsm_t *fsm, int64_t now_us)
{
    trigger_interaction(fsm,
                        now_us,
                        MOOD_GAIN_CURIOUS,
                        MASCOT_REACT_CURIOUS,
                        MASCOT_CURIOUS_HOLD_US,
                        MASCOT_BUBBLE_CURIOUS);
}

void mascot_fsm_on_shake(mascot_fsm_t *fsm, int64_t now_us)
{
    trigger_interaction(fsm,
                        now_us,
                        MOOD_GAIN_SHAKE,
                        MASCOT_REACT_SURPRISED,
                        MASCOT_SHAKE_HOLD_US,
                        MASCOT_BUBBLE_SURPRISED);
}

void mascot_fsm_mark_saved(mascot_fsm_t *fsm, int64_t now_us)
{
    if (fsm == NULL) {
        return;
    }
    fsm->last_save_us = now_us;
}

const char *mascot_bubble_text(mascot_bubble_id_t id)
{
    if ((int)id < 0 || id >= MASCOT_BUBBLE_COUNT) {
        return "";
    }
    return k_bubble_texts[id];
}
