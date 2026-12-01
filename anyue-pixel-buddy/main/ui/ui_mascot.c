/*
 * 笑虾虾（Xiao Xia Xia）全屏吉祥物主视图
 *
 * 渲染与内存策略：
 *  - 22 帧 320×320 RGB565（#0B1620 预乘）以 zlib 分帧包形式嵌入 Flash（~776 KB），
 *    占用 0 字节内部 SRAM。
 *  - 运行期在 PSRAM 分配 1 个可复用帧缓冲（204,800 B，相比旧版小悦缓冲净省 ~21 KB），
 *    仅在目标帧索引变化时调用 zlib uncompress() 解压一帧并刷新 LVGL 图像，
 *    避免 LVGL 软件缩放与内部 DMA 小缓冲分片开销。
 */

#include "ui_mascot.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "board_imu.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "pet_state.h"
#include "power_manager.h"
#include "ui_settings.h"
#include "ui_theme.h"
#include "xiaoxiaxia_anim_data.h"
#include "zlib.h"

static const char *TAG = "ui_mascot";

#define MASCOT_VIEW_W          480
#define MASCOT_VIEW_H          480
#define MASCOT_TICK_MS         50U
#define MASCOT_STATE_MS        200U
#define MASCOT_IMU_MS          100U
#define MASCOT_SHAKE_DEVIATION 4.0f
#define MASCOT_SHAKE_DEBOUNCE_US (900LL * 1000LL)

/* 由 CMake EMBED_FILES 生成，符号名取自 ui/assets/xiaoxiaxia_pack.bin */
extern const uint8_t xiaoxiaxia_pack_start[] asm("_binary_xiaoxiaxia_pack_bin_start");
extern const uint8_t xiaoxiaxia_pack_end[] asm("_binary_xiaoxiaxia_pack_bin_end");

static uint16_t *s_frame_buf;
static size_t s_pack_size;

static lv_image_dsc_t s_frame_dsc = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .flags = 0,
        .w = XIAOXIAXIA_FRAME_W,
        .h = XIAOXIAXIA_FRAME_H,
        .stride = XIAOXIAXIA_FRAME_W * 2U,
        .reserved_2 = 0,
    },
    .data_size = XIAOXIAXIA_FRAME_BYTES,
    .data = NULL,
};

static lv_obj_t *s_view;
static lv_obj_t *s_img;
static lv_obj_t *s_level_lbl;
static lv_obj_t *s_bubble_pill;
static lv_obj_t *s_bubble_lbl;

static lv_timer_t *s_anim_timer;
static lv_timer_t *s_state_timer;
static lv_timer_t *s_imu_timer;

static xiaoxiaxia_anim_id_t s_anim = XIAOXIAXIA_ANIM_IDLE;
static uint32_t s_seq = UINT32_MAX;
static uint16_t s_step_idx;
static uint16_t s_rendered_frame = UINT16_MAX;
static int64_t s_frame_end_us;

static uint8_t s_last_level = 0U;
static mascot_bubble_id_t s_last_bubble = MASCOT_BUBBLE_COUNT;
static uint32_t s_last_bubble_seq = UINT32_MAX;
static int64_t s_last_shake_us;

static xiaoxiaxia_anim_id_t anim_for_state(mascot_state_t state)
{
    if ((int)state < 0 || state >= MASCOT_STATE_COUNT) {
        return XIAOXIAXIA_ANIM_IDLE;
    }
    return (xiaoxiaxia_anim_id_t)state;
}

static void render_frame(uint16_t frame_idx)
{
    if (s_frame_buf == NULL || s_img == NULL) {
        return;
    }
    if (frame_idx == s_rendered_frame) {
        return;
    }

    const uint8_t *comp_ptr = NULL;
    uint32_t comp_size = 0U;
    uint32_t raw_size = 0U;
    if (!xiaoxiaxia_pack_get_frame(xiaoxiaxia_pack_start,
                                   s_pack_size,
                                   frame_idx,
                                   &comp_ptr,
                                   &comp_size,
                                   &raw_size)) {
        ESP_LOGW(TAG, "帧索引越界或资源包损坏: %u", (unsigned)frame_idx);
        return;
    }

    uLongf dst_len = (uLongf)XIAOXIAXIA_FRAME_BYTES;
    int ret = uncompress((Bytef *)s_frame_buf, &dst_len,
                         (const Bytef *)comp_ptr, (uLong)comp_size);
    if (ret != Z_OK || dst_len != (uLongf)raw_size) {
        ESP_LOGE(TAG, "帧 %u 解压失败: ret=%d len=%lu",
                 (unsigned)frame_idx, ret, (unsigned long)dst_len);
        return;
    }

    s_rendered_frame = frame_idx;
    lv_obj_invalidate(s_img);
}

static void apply_current_step(void)
{
    const xiaoxiaxia_anim_def_t *def = xiaoxiaxia_anim_get(s_anim);
    if (def == NULL || def->count == 0U) {
        return;
    }
    uint16_t idx = (s_step_idx < def->count) ? s_step_idx : (uint16_t)(def->count - 1U);
    render_frame(def->steps[idx].frame);
}

static void start_anim(xiaoxiaxia_anim_id_t anim)
{
    s_anim = anim;
    s_step_idx = 0U;
    apply_current_step();

    const xiaoxiaxia_anim_def_t *def = xiaoxiaxia_anim_get(anim);
    uint16_t hold_ms = (def != NULL && def->count > 0U) ? def->steps[0].ms : 400U;
    s_frame_end_us = esp_timer_get_time() + (int64_t)hold_ms * 1000LL;
}

static void advance_frame(void)
{
    const xiaoxiaxia_anim_def_t *def = xiaoxiaxia_anim_get(s_anim);
    if (def == NULL || def->count == 0U) {
        s_frame_end_us = INT64_MAX;
        return;
    }

    if ((uint16_t)(s_step_idx + 1U) < def->count) {
        s_step_idx++;
    } else if (def->loop) {
        s_step_idx = 0U;
    } else {
        s_frame_end_us = INT64_MAX;
        return;
    }

    apply_current_step();
    s_frame_end_us = esp_timer_get_time() + (int64_t)def->steps[s_step_idx].ms * 1000LL;
}

static void sync_bubble(mascot_bubble_id_t bubble, uint32_t bubble_seq)
{
    if (s_bubble_pill == NULL || s_bubble_lbl == NULL) {
        return;
    }
    if (bubble == s_last_bubble && bubble_seq == s_last_bubble_seq) {
        return;
    }

    s_last_bubble = bubble;
    s_last_bubble_seq = bubble_seq;

    const char *text = mascot_bubble_text(bubble);
    if (bubble == MASCOT_BUBBLE_NONE || text[0] == '\0') {
        lv_obj_set_hidden(s_bubble_pill, true);
    } else {
        lv_label_set_text(s_bubble_lbl, text);
        lv_obj_set_hidden(s_bubble_pill, false);
    }
}

/* ------------------------------------------------------------------ */
/* 定时器                                                              */
/* ------------------------------------------------------------------ */

static void anim_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    pet_snapshot_t snap;
    pet_state_get(&snap);

    xiaoxiaxia_anim_id_t next_anim = anim_for_state(snap.mascot_state);
    if (snap.seq != s_seq || next_anim != s_anim) {
        s_seq = snap.seq;
        start_anim(next_anim);
    }

    sync_bubble(snap.bubble, snap.bubble_seq);

    if (esp_timer_get_time() >= s_frame_end_us) {
        advance_frame();
    }
}

static void state_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    power_snapshot_t power;
    power_manager_get_snapshot(&power);

    int battery = power.pmu.ready ? power.pmu.soc_percent : -1;
    pet_state_tick(battery, power.pmu.charging);

    pet_snapshot_t snap;
    pet_state_get(&snap);

    if (s_level_lbl != NULL && snap.level != s_last_level) {
        s_last_level = snap.level;
        lv_label_set_text_fmt(s_level_lbl, "Lv.%u", (unsigned)snap.level);
    }
    sync_bubble(snap.bubble, snap.bubble_seq);
}

static void imu_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    if (ui_settings_is_open()) {
        return;
    }

    board_imu_sample_t sample;
    if (board_imu_read(&sample) != ESP_OK) {
        return;
    }

    float mag = sqrtf(sample.accel_x * sample.accel_x +
                      sample.accel_y * sample.accel_y +
                      sample.accel_z * sample.accel_z);
    float deviation = fabsf(mag - 9.81f);

    int64_t now = esp_timer_get_time();
    if (deviation > MASCOT_SHAKE_DEVIATION &&
        (now - s_last_shake_us) > MASCOT_SHAKE_DEBOUNCE_US) {
        s_last_shake_us = now;
        ESP_LOGD(TAG, "检测到摇晃（偏差 %.2f m/s2）", (double)deviation);
        pet_state_on_shake();
    }
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

void ui_mascot_on_tap(void)
{
    pet_state_on_tap();
}

void ui_mascot_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    s_pack_size = (size_t)(xiaoxiaxia_pack_end - xiaoxiaxia_pack_start);
    xiaoxiaxia_pack_info_t info = {0};
    if (!xiaoxiaxia_pack_validate(xiaoxiaxia_pack_start, s_pack_size, &info)) {
        ESP_LOGE(TAG, "笑虾虾资源包校验失败（%u 字节），视图禁用", (unsigned)s_pack_size);
        return;
    }

    s_frame_buf = heap_caps_malloc(XIAOXIAXIA_FRAME_BYTES,
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_frame_buf == NULL) {
        ESP_LOGE(TAG, "PSRAM 帧缓冲分配失败（需 %u 字节），视图禁用",
                 (unsigned)XIAOXIAXIA_FRAME_BYTES);
        return;
    }
    s_frame_dsc.data = (const uint8_t *)s_frame_buf;

    s_view = lv_obj_create(parent);
    lv_obj_set_scrollable(s_view, false);
    lv_obj_set_size(s_view, MASCOT_VIEW_W, MASCOT_VIEW_H);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);
    lv_obj_set_clickable(s_view, false);

    /* 居中的 320×320 笑虾虾主视觉 */
    s_img = lv_image_create(s_view);
    lv_image_set_src(s_img, &s_frame_dsc);
    lv_obj_set_size(s_img, XIAOXIAXIA_FRAME_W, XIAOXIAXIA_FRAME_H);
    lv_obj_align(s_img, LV_ALIGN_CENTER, 0, 16);
    lv_obj_set_clickable(s_img, false);

    /* 左上角等级胶囊：暖金圆点 + 30px Lv.N */
    lv_obj_t *level_pill = lv_obj_create(s_view);
    lv_obj_set_scrollable(level_pill, false);
    lv_obj_set_size(level_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(level_pill, LV_ALIGN_TOP_LEFT, 32, 26);
    lv_obj_set_style_bg_color(level_pill, lv_color_hex(UI_THEME_COLOR_SURFACE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(level_pill, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(level_pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(level_pill, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(level_pill, 18, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(level_pill, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(level_pill, 16, LV_PART_MAIN);
    lv_obj_set_flex_flow(level_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(level_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(level_pill, 8, LV_PART_MAIN);
    lv_obj_set_clickable(level_pill, false);

    lv_obj_t *dot = lv_obj_create(level_pill);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 10, 10);
    lv_obj_set_style_bg_color(dot, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(dot, 5, LV_PART_MAIN);
    lv_obj_set_clickable(dot, false);

    s_level_lbl = lv_label_create(level_pill);
    lv_label_set_text(s_level_lbl, "Lv.1");
    lv_obj_set_style_text_font(s_level_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_level_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_SUB), LV_PART_MAIN);
    lv_obj_set_clickable(s_level_lbl, false);

    /* 右上角粤语短句互动气泡（30px Medium，限宽防遮挡等级胶囊） */
    s_bubble_pill = lv_obj_create(s_view);
    lv_obj_set_scrollable(s_bubble_pill, false);
    lv_obj_set_size(s_bubble_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(s_bubble_pill, LV_ALIGN_TOP_RIGHT, -32, 24);
    lv_obj_set_style_bg_color(s_bubble_pill, lv_color_hex(UI_THEME_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_bubble_pill, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_bubble_pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_bubble_pill, lv_color_hex(0x2D455E), LV_PART_MAIN);
    lv_obj_set_style_radius(s_bubble_pill, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_bubble_pill, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_bubble_pill, 16, LV_PART_MAIN);
    lv_obj_set_clickable(s_bubble_pill, false);
    lv_obj_set_hidden(s_bubble_pill, true);

    s_bubble_lbl = lv_label_create(s_bubble_pill);
    lv_label_set_text(s_bubble_lbl, "");
    lv_obj_set_style_text_font(s_bubble_lbl, ui_theme_font_body(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_bubble_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_style_max_width(s_bubble_lbl, 250, LV_PART_MAIN);
    lv_label_set_long_mode(s_bubble_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_clickable(s_bubble_lbl, false);

    pet_snapshot_t snap;
    pet_state_get(&snap);
    s_seq = snap.seq;
    s_last_level = snap.level;
    lv_label_set_text_fmt(s_level_lbl, "Lv.%u", (unsigned)snap.level);
    start_anim(anim_for_state(snap.mascot_state));
    sync_bubble(snap.bubble, snap.bubble_seq);

    s_anim_timer = lv_timer_create(anim_timer_cb, MASCOT_TICK_MS, NULL);
    s_state_timer = lv_timer_create(state_timer_cb, MASCOT_STATE_MS, NULL);
    s_imu_timer = lv_timer_create(imu_timer_cb, MASCOT_IMU_MS, NULL);

    ESP_LOGI(TAG, "笑虾虾全屏视图就绪：资源包 %u B (%u 帧 %ux%u)，PSRAM 缓冲 %u B",
             (unsigned)s_pack_size,
             (unsigned)info.frame_count,
             (unsigned)info.width,
             (unsigned)info.height,
             (unsigned)XIAOXIAXIA_FRAME_BYTES);
}

void ui_mascot_set_active(bool active)
{
    if (s_view == NULL) {
        return;
    }

    if (active) {
        s_frame_end_us = esp_timer_get_time() + 100LL * 1000LL;
        if (s_anim_timer != NULL) {
            lv_timer_resume(s_anim_timer);
        }
        if (s_state_timer != NULL) {
            lv_timer_resume(s_state_timer);
            state_timer_cb(s_state_timer);
        }
        if (s_imu_timer != NULL) {
            lv_timer_resume(s_imu_timer);
        }
    } else {
        if (s_anim_timer != NULL) {
            lv_timer_pause(s_anim_timer);
        }
        if (s_state_timer != NULL) {
            lv_timer_pause(s_state_timer);
        }
        if (s_imu_timer != NULL) {
            lv_timer_pause(s_imu_timer);
        }
    }
}
