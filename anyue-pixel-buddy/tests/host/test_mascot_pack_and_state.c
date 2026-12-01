#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "mascot_logic.h"
#include "xiaoxiaxia_anim_data.h"

#ifndef XIAOXIAXIA_PACK_PATH
#define XIAOXIAXIA_PACK_PATH "main/ui/assets/xiaoxiaxia_pack.bin"
#endif

static uint8_t *read_file_all(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    assert(fseek(f, 0, SEEK_END) == 0);
    long sz = ftell(f);
    assert(sz > 0);
    rewind(f);

    uint8_t *buf = malloc((size_t)sz);
    assert(buf != NULL);
    assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    fclose(f);
    *out_len = (size_t)sz;
    return buf;
}

static void test_pack_validation_and_decompress_all_frames(void)
{
    size_t pack_size = 0;
    uint8_t *pack = read_file_all(XIAOXIAXIA_PACK_PATH, &pack_size);

    xiaoxiaxia_pack_info_t info = {0};
    assert(xiaoxiaxia_pack_validate(pack, pack_size, &info));
    assert(info.version == XIAOXIAXIA_PACK_VERSION);
    assert(info.frame_count == XIAOXIAXIA_FRAME_COUNT);
    assert(info.width == XIAOXIAXIA_FRAME_W);
    assert(info.height == XIAOXIAXIA_FRAME_H);
    assert(info.bg_rgb888 == XIAOXIAXIA_BG_COLOR);

    /* 损坏 magic 必须被拒绝 */
    pack[0] ^= 0x55U;
    assert(!xiaoxiaxia_pack_validate(pack, pack_size, NULL));
    pack[0] ^= 0x55U;
    assert(xiaoxiaxia_pack_validate(pack, pack_size, NULL));

    /* 验证全量 8 组动画表步骤均在合法索引与有效耗时内 */
    for (int a = 0; a < XIAOXIAXIA_ANIM_COUNT; a++) {
        const xiaoxiaxia_anim_def_t *def = xiaoxiaxia_anim_get((xiaoxiaxia_anim_id_t)a);
        assert(def != NULL);
        assert(def->count > 0U);
        for (uint16_t s = 0; s < def->count; s++) {
            assert(def->steps[s].frame < XIAOXIAXIA_FRAME_COUNT);
            assert(def->steps[s].ms > 0U);
        }
    }

    /* 解压全部 22 帧并检查尺寸及像素非全零/非常量 */
    uint8_t *raw = malloc(XIAOXIAXIA_FRAME_BYTES);
    assert(raw != NULL);

    for (uint16_t i = 0; i < XIAOXIAXIA_FRAME_COUNT; i++) {
        const uint8_t *ptr = NULL;
        uint32_t comp_sz = 0;
        uint32_t raw_sz = 0;
        assert(xiaoxiaxia_pack_get_frame(pack, pack_size, i, &ptr, &comp_sz, &raw_sz));
        assert(ptr != NULL && comp_sz > 0U && raw_sz == XIAOXIAXIA_FRAME_BYTES);

        uLongf dst_len = XIAOXIAXIA_FRAME_BYTES;
        int rc = uncompress(raw, &dst_len, ptr, comp_sz);
        assert(rc == Z_OK);
        assert(dst_len == XIAOXIAXIA_FRAME_BYTES);

        int has_non_bg = 0;
        for (size_t px = 0; px < XIAOXIAXIA_FRAME_BYTES; px += 2U) {
            if (raw[px] != raw[0] || raw[px + 1U] != raw[1]) {
                has_non_bg = 1;
                break;
            }
        }
        assert(has_non_bg == 1);
    }

    free(raw);
    free(pack);
}

static void test_mascot_fsm_interactions_and_bubbles(void)
{
    mascot_fsm_t fsm;
    int64_t t = 1000LL * 1000LL;
    mascot_fsm_init(&fsm, t, 0U, MASCOT_MOOD_DEFAULT, 1U, 6LL * 1000LL * 1000LL);

    assert(fsm.state == MASCOT_STATE_IDLE);
    assert(fsm.level == 1U);
    assert(fsm.mood == MASCOT_MOOD_DEFAULT);
    assert(fsm.bubble == MASCOT_BUBBLE_NONE);

    /* 4 连击覆盖：哈哈~ -> 早晨好 -> 你来啦 -> 咦？(curious) */
    mascot_fsm_on_tap(&fsm, t);
    assert(fsm.state == MASCOT_STATE_HAPPY);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "哈哈~") == 0);
    assert(fsm.mood == 63U);

    t += 300LL * 1000LL;
    mascot_fsm_on_tap(&fsm, t);
    assert(fsm.state == MASCOT_STATE_HAPPY);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "早晨好") == 0);

    t += 300LL * 1000LL;
    mascot_fsm_on_tap(&fsm, t);
    assert(fsm.state == MASCOT_STATE_HAPPY);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "你来啦") == 0);

    t += 300LL * 1000LL;
    mascot_fsm_on_tap(&fsm, t);
    assert(fsm.state == MASCOT_STATE_CURIOUS);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "咦？") == 0);

    /* 摇晃 -> SURPRISED + 哇！ */
    t += 300LL * 1000LL;
    mascot_fsm_on_shake(&fsm, t);
    assert(fsm.state == MASCOT_STATE_SURPRISED);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "哇！") == 0);

    /* 反应到期回落 IDLE；气泡到期后消失 */
    t += MASCOT_SHAKE_HOLD_US + 50LL * 1000LL;
    (void)mascot_fsm_tick(&fsm, t, 80, false, 6LL * 1000LL * 1000LL);
    assert(fsm.state == MASCOT_STATE_IDLE);
    assert(fsm.bubble != MASCOT_BUBBLE_NONE);

    t += MASCOT_BUBBLE_HOLD_US;
    (void)mascot_fsm_tick(&fsm, t, 80, false, 6LL * 1000LL * 1000LL);
    assert(fsm.bubble == MASCOT_BUBBLE_NONE);
}

static void test_mascot_sleep_wake_low_battery_and_nvs_throttle(void)
{
    mascot_fsm_t fsm;
    int64_t t = 0;
    mascot_fsm_init(&fsm, t, 49U, 80U, 1U, 10LL * 1000LL * 1000LL);

    /* 第 50 次互动触发升级到 Lv.2 */
    mascot_fsm_on_tap(&fsm, t);
    assert(fsm.interactions == 50U);
    assert(fsm.level == 2U);
    assert(fsm.dirty);

    /* 未满 30s 不触发 NVS 保存；满 30s 触发并在 mark_saved 后节流 */
    assert(!mascot_fsm_tick(&fsm, 20LL * 1000LL * 1000LL, 85, false, 10LL * 1000LL * 1000LL));
    assert(mascot_fsm_tick(&fsm, 31LL * 1000LL * 1000LL, 85, false, 10LL * 1000LL * 1000LL));
    fsm.dirty = false;
    mascot_fsm_mark_saved(&fsm, 31LL * 1000LL * 1000LL);

    /* 久置 90s 入睡 -> 轻触唤醒 */
    t = MASCOT_SLEEP_AFTER_US + 1000LL * 1000LL;
    (void)mascot_fsm_tick(&fsm, t, 85, false, 10LL * 1000LL * 1000LL);
    assert(fsm.sleeping);
    assert(fsm.state == MASCOT_STATE_SLEEPY);

    mascot_fsm_on_tap(&fsm, t);
    assert(!fsm.sleeping);
    assert(fsm.state == MASCOT_STATE_WAKE_UP);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "醒来啦") == 0);

    /* 等唤醒完成后测试低电量 (<15% 且未充电) 与充电恢复 */
    t += MASCOT_WAKEUP_HOLD_US + 1000LL;
    (void)mascot_fsm_tick(&fsm, t, 12, false, 10LL * 1000LL * 1000LL);
    assert(fsm.state == MASCOT_STATE_LOW_BATTERY);
    assert(strcmp(mascot_bubble_text(fsm.bubble), "该休息啦") == 0);

    (void)mascot_fsm_tick(&fsm, t + 1000LL * 1000LL, 12, true, 10LL * 1000LL * 1000LL);
    assert(fsm.state != MASCOT_STATE_LOW_BATTERY);
}

int main(void)
{
    test_pack_validation_and_decompress_all_frames();
    test_mascot_fsm_interactions_and_bubbles();
    test_mascot_sleep_wake_low_battery_and_nvs_throttle();
    printf("test_mascot_pack_and_state: ALL PASSED\n");
    return 0;
}
