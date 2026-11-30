/*
 * 数字宠物主视图
 *
 * 渲染策略：
 *   精灵表以 ARGB8888 二进制嵌入 flash（CMake EMBED_FILES），不占 RAM。
 *   不使用 lv_image 的 scale 变换——LVGL 的软件变换会按 2 行一条带反复 malloc
 *   （MAX_BUF_SIZE 仅 4×480×2 字节），一个 336×336 的放大帧要切上百次，
 *   帧率不可接受。这里改为：帧变化时一次性把 48×48 单元按整数倍最近邻展开到
 *   PSRAM 帧缓冲，之后只触发重绘。
 *
 *   因此帧缓冲为 RGB565，精灵已按固定背景色 #0B162C 预乘合成；
 *   若将来改用渐变或场景背景，需要改成带 alpha 的缓冲格式。
 *
 * 交互：
 *   触摸手势在本层判定（位移 > 阈值算滑动，否则算轻触）；摇晃由 IMU 10 Hz 采样判定。
 */

#include "ui_pet.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>

#include "board_imu.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "pet_anim_data.h"
#include "pet_state.h"
#include "power_manager.h"
#include "ui_fonts.h"
#include "ui_settings.h"

static const char *TAG = "ui_pet";

#define PET_VIEW_TOP        48
#define PET_VIEW_H          380                      /* 480 - 顶栏(48) - 底部导航栏(52) */
#define PET_SCALE           7U                       /* 整数倍放大 */
#define PET_OUT             (PET_CELL * PET_SCALE)   /* 336 */
#define PET_OUT_BYTES       (PET_OUT * PET_OUT * 2U)

#define PET_BG_COLOR        0x0B162C

#define PET_TICK_MS         50U
#define PET_STATE_MS        200U
#define PET_IMU_MS          100U

#define PET_SWIPE_MIN_PX    36
#define PET_TAP_MAX_US      (600LL * 1000LL)
#define PET_SHAKE_DEVIATION 4.0f
#define PET_SHAKE_DEBOUNCE_US (900LL * 1000LL)

/* 由 CMake EMBED_FILES 生成，符号名取自文件名 xiaoyue_sheet.bin */
extern const uint8_t xiaoyue_sheet_start[] asm("_binary_xiaoyue_sheet_bin_start");
extern const uint8_t xiaoyue_sheet_end[] asm("_binary_xiaoyue_sheet_bin_end");

static uint16_t *s_frame_buf;
static uint16_t s_sx_map[PET_OUT];

static lv_image_dsc_t s_frame_dsc = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .flags = 0,
        .w = PET_OUT,
        .h = PET_OUT,
        .stride = PET_OUT * 2,
        .reserved_2 = 0,
    },
    .data_size = PET_OUT_BYTES,
    .data = NULL,
};

static lv_obj_t *s_view;
static lv_obj_t *s_img;
static lv_obj_t *s_name_lbl;
static lv_obj_t *s_mood_lbl;
static lv_timer_t *s_anim_timer;
static lv_timer_t *s_state_timer;
static lv_timer_t *s_imu_timer;

static pet_anim_id_t s_anim = PET_ANIM_IDLE;
static uint32_t s_seq;
static uint16_t s_frame;
static int64_t s_frame_end_us;

static bool s_pressed;
static lv_point_t s_press_point;
static int64_t s_press_us;
static int64_t s_last_shake_us;

static const uint8_t *s_sheet;

/* ------------------------------------------------------------------ */
/* 帧合成                                                              */
/* ------------------------------------------------------------------ */

static inline uint16_t pack_rgb565(uint32_t r, uint32_t g, uint32_t b)
{
    return (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

static void render_cell(uint8_t cell)
{
    if (s_frame_buf == NULL || s_sheet == NULL) {
        return;
    }

    const int cell_x = (cell % PET_COLS) * PET_CELL;
    const int cell_y = (cell / PET_COLS) * PET_CELL;
    const uint8_t *cell_src = s_sheet + ((size_t)cell_y * PET_SHEET_W + (size_t)cell_x) * 4U;

    /* 背景按 RGB565 预先打包，alpha=0 的像素直接写它 */
    const uint16_t bg = pack_rgb565(0x0B, 0x16, 0x2C);

    for (int y = 0; y < PET_OUT; y++) {
        const uint8_t *src_row = cell_src + (size_t)(y / PET_SCALE) * PET_SHEET_W * 4U;
        uint16_t *dst_row = s_frame_buf + (size_t)y * PET_OUT;

        for (int x = 0; x < PET_OUT; x++) {
            const uint8_t *p = src_row + (size_t)s_sx_map[x] * 4U;
            uint32_t a = p[3];

            if (a == 0U) {
                dst_row[x] = bg;
            } else if (a == 255U) {
                dst_row[x] = pack_rgb565(p[2], p[1], p[0]);
            } else {
                /* 只有边缘少量像素需要混合 */
                uint32_t inv = 255U - a;
                uint32_t r = ((uint32_t)p[2] * a + 0x0BU * inv) / 255U;
                uint32_t g = ((uint32_t)p[1] * a + 0x16U * inv) / 255U;
                uint32_t b = ((uint32_t)p[0] * a + 0x2CU * inv) / 255U;
                dst_row[x] = pack_rgb565(r, g, b);
            }
        }
    }

    lv_obj_invalidate(s_img);
}

static void apply_frame(void)
{
    const pet_anim_def_t *def = &pet_anims[s_anim];
    if (def->count == 0U) {
        return;
    }

    uint16_t index = (s_frame < def->count) ? s_frame : (uint16_t)(def->count - 1U);
    render_cell(def->steps[index].cell);
}

static void start_anim(pet_anim_id_t anim)
{
    s_anim = anim;
    s_frame = 0;
    apply_frame();

    const pet_anim_def_t *def = &pet_anims[anim];
    s_frame_end_us = esp_timer_get_time() + (int64_t)def->steps[0].ms * 1000LL;
}

static void advance_frame(void)
{
    const pet_anim_def_t *def = &pet_anims[s_anim];

    if ((uint16_t)(s_frame + 1U) < def->count) {
        s_frame++;
    } else if (def->loop) {
        s_frame = 0;
    } else {
        s_frame_end_us = INT64_MAX;   /* 播放一次且到末帧：停住等状态机切换 */
        return;
    }

    apply_frame();
    s_frame_end_us = esp_timer_get_time() + (int64_t)def->steps[s_frame].ms * 1000LL;
}

/* ------------------------------------------------------------------ */
/* 定时器                                                              */
/* ------------------------------------------------------------------ */

static void anim_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    pet_snapshot_t snap;
    pet_state_get(&snap);

    if (snap.seq != s_seq || snap.anim != s_anim) {
        s_seq = snap.seq;
        start_anim(snap.anim);
    }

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

    if (s_name_lbl != NULL) {
        lv_label_set_text_fmt(s_name_lbl, "小悦  Lv.%u", (unsigned)snap.level);
    }
    if (s_mood_lbl != NULL) {
        lv_label_set_text_fmt(s_mood_lbl, "心情 %u%%", (unsigned)snap.mood);
    }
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
    if (deviation > PET_SHAKE_DEVIATION && (now - s_last_shake_us) > PET_SHAKE_DEBOUNCE_US) {
        s_last_shake_us = now;
        ESP_LOGD(TAG, "检测到摇晃（偏差 %.2f m/s2）", (double)deviation);
        pet_state_on_shake();
    }
}

/* ------------------------------------------------------------------ */
/* 触摸手势                                                            */
/* ------------------------------------------------------------------ */

static void on_view_pressed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_PRESSED) {
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) {
        return;
    }

    lv_indev_get_point(indev, &s_press_point);
    s_press_us = esp_timer_get_time();
    s_pressed = true;
}

static void on_view_released(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) {
        return;
    }

    if (!s_pressed) {
        return;
    }
    s_pressed = false;

    if (code == LV_EVENT_PRESS_LOST) {
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) {
        return;
    }

    lv_point_t point;
    lv_indev_get_point(indev, &point);

    int32_t dx = point.x - s_press_point.x;
    int32_t dy = point.y - s_press_point.y;
    int32_t abs_dx = (dx < 0) ? -dx : dx;
    int32_t abs_dy = (dy < 0) ? -dy : dy;
    int64_t duration = esp_timer_get_time() - s_press_us;

    if (abs_dx > PET_SWIPE_MIN_PX || abs_dy > PET_SWIPE_MIN_PX) {
        ESP_LOGD(TAG, "滑动手势 dx=%d dy=%d", (int)dx, (int)dy);
        pet_state_on_swipe();
    } else if (duration < PET_TAP_MAX_US) {
        ESP_LOGD(TAG, "轻触手势");
        pet_state_on_tap();
    }
}

/* ------------------------------------------------------------------ */
/* 初始化                                                              */
/* ------------------------------------------------------------------ */

void ui_pet_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    s_sheet = xiaoyue_sheet_start;
    size_t sheet_size = (size_t)(xiaoyue_sheet_end - xiaoyue_sheet_start);
    if (sheet_size < (size_t)PET_SHEET_W * PET_SHEET_H * 4U) {
        ESP_LOGE(TAG, "精灵表尺寸异常（%u 字节），宠物视图禁用", (unsigned)sheet_size);
        return;
    }

    s_frame_buf = heap_caps_malloc(PET_OUT_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_frame_buf == NULL) {
        ESP_LOGE(TAG, "PSRAM 帧缓冲分配失败（需 %u 字节），宠物视图禁用", (unsigned)PET_OUT_BYTES);
        return;
    }
    s_frame_dsc.data = (const uint8_t *)s_frame_buf;

    for (int x = 0; x < PET_OUT; x++) {
        s_sx_map[x] = (uint16_t)(x / PET_SCALE);
    }

    s_view = lv_obj_create(parent);
    lv_obj_set_scrollable(s_view, false);
    lv_obj_set_size(s_view, 480, PET_VIEW_H);
    lv_obj_set_pos(s_view, 0, PET_VIEW_TOP);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(PET_BG_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);
    lv_obj_set_clickable(s_view, true);
    lv_obj_add_event_cb(s_view, on_view_pressed, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_view, on_view_released, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_view, on_view_released, LV_EVENT_PRESS_LOST, NULL);

    s_img = lv_image_create(s_view);
    lv_image_set_src(s_img, &s_frame_dsc);
    lv_obj_set_size(s_img, PET_OUT, PET_OUT);
    lv_obj_align(s_img, LV_ALIGN_CENTER, 0, 2);
    lv_obj_set_clickable(s_img, false);

    s_name_lbl = lv_label_create(s_view);
    lv_label_set_text(s_name_lbl, "小悦  Lv.1");
    lv_obj_set_style_text_font(s_name_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_name_lbl, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
    lv_obj_align(s_name_lbl, LV_ALIGN_TOP_LEFT, 18, 6);

    s_mood_lbl = lv_label_create(s_view);
    lv_label_set_text(s_mood_lbl, "心情 60%");
    lv_obj_set_style_text_font(s_mood_lbl, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_mood_lbl, lv_color_hex(0x22D3EE), LV_PART_MAIN);
    lv_obj_align(s_mood_lbl, LV_ALIGN_TOP_RIGHT, -18, 6);

    lv_obj_t *hint = lv_label_create(s_view);
    lv_label_set_text(hint, "轻触 · 滑动 · 摇晃");
    lv_obj_set_style_text_font(hint, ui_font_body_18(), LV_PART_MAIN);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x64748B), LV_PART_MAIN);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    start_anim(PET_ANIM_IDLE);

    s_anim_timer = lv_timer_create(anim_timer_cb, PET_TICK_MS, NULL);
    s_state_timer = lv_timer_create(state_timer_cb, PET_STATE_MS, NULL);
    s_imu_timer = lv_timer_create(imu_timer_cb, PET_IMU_MS, NULL);

    ESP_LOGI(TAG, "宠物视图已创建：精灵表 %u 字节，帧缓冲 %u 字节（PSRAM）",
             (unsigned)sheet_size, (unsigned)PET_OUT_BYTES);
}

void ui_pet_set_active(bool active)
{
    if (s_view == NULL) {
        return;
    }

    lv_obj_set_hidden(s_view, !active);

    if (active) {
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
