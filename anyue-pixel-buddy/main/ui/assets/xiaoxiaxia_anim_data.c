/*
 * 本文件由 tools/gen_xiaoxiaxia_assets.py 自动生成，请勿手工修改。
 */

#include "xiaoxiaxia_anim_data.h"

#include <stddef.h>

static const xiaoxiaxia_anim_step_t s_steps_idle[] = { {0U, 1800U}, {1U, 1100U}, {0U, 1500U}, {2U, 650U} };
static const xiaoxiaxia_anim_step_t s_steps_blink[] = { {0U, 220U}, {6U, 420U}, {1U, 420U}, {0U, 260U} };
static const xiaoxiaxia_anim_step_t s_steps_happy[] = { {2U, 240U}, {3U, 240U}, {4U, 280U}, {5U, 240U} };
static const xiaoxiaxia_anim_step_t s_steps_curious[] = { {6U, 360U}, {7U, 420U}, {8U, 380U} };
static const xiaoxiaxia_anim_step_t s_steps_surprised[] = { {9U, 200U}, {10U, 320U}, {11U, 450U}, {10U, 260U} };
static const xiaoxiaxia_anim_step_t s_steps_sleepy[] = { {12U, 700U}, {13U, 820U}, {14U, 760U} };
static const xiaoxiaxia_anim_step_t s_steps_wake_up[] = { {15U, 380U}, {16U, 460U}, {17U, 460U}, {18U, 520U} };
static const xiaoxiaxia_anim_step_t s_steps_low_battery[] = { {19U, 640U}, {20U, 720U}, {21U, 640U} };

const xiaoxiaxia_anim_def_t xiaoxiaxia_anims[XIAOXIAXIA_ANIM_COUNT] = {
    [XIAOXIAXIA_ANIM_IDLE] = { "idle", s_steps_idle, 4U, true },
    [XIAOXIAXIA_ANIM_BLINK] = { "blink", s_steps_blink, 4U, false },
    [XIAOXIAXIA_ANIM_HAPPY] = { "happy", s_steps_happy, 4U, true },
    [XIAOXIAXIA_ANIM_CURIOUS] = { "curious", s_steps_curious, 3U, true },
    [XIAOXIAXIA_ANIM_SURPRISED] = { "surprised", s_steps_surprised, 4U, false },
    [XIAOXIAXIA_ANIM_SLEEPY] = { "sleepy", s_steps_sleepy, 3U, true },
    [XIAOXIAXIA_ANIM_WAKE_UP] = { "wake-up", s_steps_wake_up, 4U, false },
    [XIAOXIAXIA_ANIM_LOW_BATTERY] = { "low-battery", s_steps_low_battery, 3U, true },
};

static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

const xiaoxiaxia_anim_def_t *xiaoxiaxia_anim_get(xiaoxiaxia_anim_id_t anim)
{
    if ((int)anim < 0 || anim >= XIAOXIAXIA_ANIM_COUNT) {
        return &xiaoxiaxia_anims[XIAOXIAXIA_ANIM_IDLE];
    }
    return &xiaoxiaxia_anims[anim];
}

bool xiaoxiaxia_pack_validate(const uint8_t *pack, size_t pack_size, xiaoxiaxia_pack_info_t *out_info)
{
    if (pack == NULL || pack_size < XIAOXIAXIA_PACK_HDR_SIZE) {
        return false;
    }
    if (pack[0] != XIAOXIAXIA_PACK_MAGIC0 || pack[1] != XIAOXIAXIA_PACK_MAGIC1 ||
        pack[2] != XIAOXIAXIA_PACK_MAGIC2 || pack[3] != XIAOXIAXIA_PACK_MAGIC3) {
        return false;
    }
    uint16_t version = read_u16_le(pack + 4);
    uint16_t count = read_u16_le(pack + 6);
    uint16_t w = read_u16_le(pack + 8);
    uint16_t h = read_u16_le(pack + 10);
    uint32_t bg = read_u32_le(pack + 12);
    if (version != XIAOXIAXIA_PACK_VERSION || count != XIAOXIAXIA_FRAME_COUNT ||
        w != XIAOXIAXIA_FRAME_W || h != XIAOXIAXIA_FRAME_H || bg != XIAOXIAXIA_BG_COLOR) {
        return false;
    }
    size_t min_bytes = (size_t)XIAOXIAXIA_PACK_HDR_SIZE + (size_t)count * XIAOXIAXIA_PACK_DIR_SIZE;
    if (pack_size < min_bytes) {
        return false;
    }
    for (uint16_t i = 0; i < count; i++) {
        const uint8_t *entry = pack + XIAOXIAXIA_PACK_HDR_SIZE + (size_t)i * XIAOXIAXIA_PACK_DIR_SIZE;
        uint32_t offset = read_u32_le(entry);
        uint32_t comp_size = read_u32_le(entry + 4);
        uint32_t raw_size = read_u32_le(entry + 8);
        if (comp_size == 0U || raw_size != XIAOXIAXIA_FRAME_BYTES) {
            return false;
        }
        if ((size_t)offset < min_bytes || (size_t)offset > pack_size ||
            (size_t)comp_size > (pack_size - (size_t)offset)) {
            return false;
        }
    }
    if (out_info != NULL) {
        out_info->version = version;
        out_info->frame_count = count;
        out_info->width = w;
        out_info->height = h;
        out_info->bg_rgb888 = bg;
    }
    return true;
}

bool xiaoxiaxia_pack_get_frame(const uint8_t *pack, size_t pack_size,
                               uint16_t frame_idx,
                               const uint8_t **out_ptr,
                               uint32_t *out_comp_size,
                               uint32_t *out_raw_size)
{
    if (pack == NULL || frame_idx >= XIAOXIAXIA_FRAME_COUNT ||
        pack_size < (size_t)XIAOXIAXIA_PACK_HDR_SIZE + (size_t)XIAOXIAXIA_FRAME_COUNT * XIAOXIAXIA_PACK_DIR_SIZE) {
        return false;
    }
    const uint8_t *entry = pack + XIAOXIAXIA_PACK_HDR_SIZE + (size_t)frame_idx * XIAOXIAXIA_PACK_DIR_SIZE;
    uint32_t offset = read_u32_le(entry);
    uint32_t comp_size = read_u32_le(entry + 4);
    uint32_t raw_size = read_u32_le(entry + 8);
    if (comp_size == 0U || raw_size != XIAOXIAXIA_FRAME_BYTES ||
        (size_t)offset > pack_size || (size_t)comp_size > (pack_size - (size_t)offset)) {
        return false;
    }
    if (out_ptr != NULL) {
        *out_ptr = pack + offset;
    }
    if (out_comp_size != NULL) {
        *out_comp_size = comp_size;
    }
    if (out_raw_size != NULL) {
        *out_raw_size = raw_size;
    }
    return true;
}
