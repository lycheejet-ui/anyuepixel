#pragma once

/*
 * 本文件由 tools/gen_xiaoxiaxia_assets.py 自动生成，请勿手工修改。
 * 笑虾虾（Xiao Xia Xia）压缩帧包描述与纯 C 校验解析接口。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XIAOXIAXIA_PACK_MAGIC0  0x58U
#define XIAOXIAXIA_PACK_MAGIC1  0x58U
#define XIAOXIAXIA_PACK_MAGIC2  0x58U
#define XIAOXIAXIA_PACK_MAGIC3  0x50U
#define XIAOXIAXIA_PACK_VERSION 1U
#define XIAOXIAXIA_PACK_HDR_SIZE 16U
#define XIAOXIAXIA_PACK_DIR_SIZE 12U
#define XIAOXIAXIA_FRAME_W      368U
#define XIAOXIAXIA_FRAME_H      368U
#define XIAOXIAXIA_FRAME_BYTES  270848U
#define XIAOXIAXIA_FRAME_COUNT  22U
#define XIAOXIAXIA_BG_COLOR     0x0B1620U

typedef struct {
    uint16_t frame;
    uint16_t ms;
} xiaoxiaxia_anim_step_t;

typedef enum {
    XIAOXIAXIA_ANIM_IDLE = 0,
    XIAOXIAXIA_ANIM_BLINK = 1,
    XIAOXIAXIA_ANIM_HAPPY = 2,
    XIAOXIAXIA_ANIM_CURIOUS = 3,
    XIAOXIAXIA_ANIM_SURPRISED = 4,
    XIAOXIAXIA_ANIM_SLEEPY = 5,
    XIAOXIAXIA_ANIM_WAKE_UP = 6,
    XIAOXIAXIA_ANIM_LOW_BATTERY = 7,
    XIAOXIAXIA_ANIM_COUNT = 8
} xiaoxiaxia_anim_id_t;

typedef struct {
    const char *name;
    const xiaoxiaxia_anim_step_t *steps;
    uint16_t count;
    bool loop;
} xiaoxiaxia_anim_def_t;

typedef struct {
    uint16_t version;
    uint16_t frame_count;
    uint16_t width;
    uint16_t height;
    uint32_t bg_rgb888;
} xiaoxiaxia_pack_info_t;

extern const xiaoxiaxia_anim_def_t xiaoxiaxia_anims[XIAOXIAXIA_ANIM_COUNT];

const xiaoxiaxia_anim_def_t *xiaoxiaxia_anim_get(xiaoxiaxia_anim_id_t anim);
bool xiaoxiaxia_pack_validate(const uint8_t *pack, size_t pack_size, xiaoxiaxia_pack_info_t *out_info);
bool xiaoxiaxia_pack_get_frame(const uint8_t *pack, size_t pack_size,
                               uint16_t frame_idx,
                               const uint8_t **out_ptr,
                               uint32_t *out_comp_size,
                               uint32_t *out_raw_size);

#ifdef __cplusplus
}
#endif
