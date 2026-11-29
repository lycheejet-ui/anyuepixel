#pragma once

/*
 * 本文件由 tools/gen_pet_assets.py 自动生成，请勿手工修改。
 * 帧坐标与时长来自 xiaoyue_pack/spritesheet.json。
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_SHEET_W     384
#define PET_SHEET_H     336
#define PET_CELL        48
#define PET_COLS        8
#define PET_FRAME_COUNT 49

/* 精灵表单元索引与停留时长（ms） */
typedef struct {
    uint8_t cell;
    uint16_t ms;
} pet_anim_step_t;

typedef enum {
    PET_ANIM_IDLE = 0,
    PET_ANIM_BLINK = 1,
    PET_ANIM_WALK = 2,
    PET_ANIM_SCAN = 3,
    PET_ANIM_HAPPY = 4,
    PET_ANIM_CURIOUS = 5,
    PET_ANIM_SURPRISED = 6,
    PET_ANIM_SLEEPY = 7,
    PET_ANIM_WAKE_UP = 8,
    PET_ANIM_LOW_BATTERY = 9,
    PET_ANIM_FOUND = 10,
    PET_ANIM_ROUTE = 11,
    PET_ANIM_DONE = 12,
    PET_ANIM_COUNT
} pet_anim_id_t;

typedef struct {
    const char *name;
    const pet_anim_step_t *steps;
    uint16_t count;
    bool loop;
} pet_anim_def_t;

extern const pet_anim_def_t pet_anims[PET_ANIM_COUNT];

/* 按名称查找动画，找不到返回 -1 */
int pet_anim_find(const char *name);

#ifdef __cplusplus
}
#endif
