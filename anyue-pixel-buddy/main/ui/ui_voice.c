/*
 * 笑虾虾语音助手（Voice-First, Mascot-Driven）全屏页面
 *
 * 严格遵循 VOICE_ASSISTANT_SPEC.md：
 *  - 全屏 480×480 #0B1620 底 + 464×464 圆角深墨卡（#131E29 -> #0B121A）。
 *  - 复用 xiaoxiaxia_pack.bin 实时抽取下采样 160×160 笑虾虾头像（PSRAM 仅 51,200 B）：
 *      IDLE      -> frame 0  (base_front)
 *      LISTENING -> frame 1  (base_3quarter)
 *      THINKING  -> frames 6..8 (curious_01..03)
 *      SPEAKING / SUCCESS -> frames 2..5 (happy_01..04)
 *      ERROR     -> frame 19 (low-battery_01)
 *  - 零实时转录文字、零聊天气泡、零技术状态码。
 */

#include "ui_voice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assistant_ui_adapter.h"
#include "chat_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lvgl.h"
#include "settings_store.h"
#include "ui_gesture.h"
#include "ui_theme.h"
#include "voice_logic.h"
#include "voice_service.h"
#include "xiaoxiaxia_anim_data.h"
#include "zlib.h"

static const char *TAG = "ui_voice";

#define VOICE_VIEW_SIZE      480
#define VOICE_CARD_SIZE      464
#define VOICE_AVATAR_SIZE    160U
#define VOICE_AVATAR_BYTES   (VOICE_AVATAR_SIZE * VOICE_AVATAR_SIZE * 2U)
#define VOICE_TICK_MS        100U

extern const uint8_t xiaoxiaxia_pack_start[] asm("_binary_xiaoxiaxia_pack_bin_start");
extern const uint8_t xiaoxiaxia_pack_end[] asm("_binary_xiaoxiaxia_pack_bin_end");

static uint16_t *s_avatar_buf;
static size_t s_pack_size;
static uint16_t s_rendered_frame = UINT16_MAX;

static lv_image_dsc_t s_avatar_dsc = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .flags = 0,
        .w = VOICE_AVATAR_SIZE,
        .h = VOICE_AVATAR_SIZE,
        .stride = VOICE_AVATAR_SIZE * 2U,
        .reserved_2 = 0,
    },
    .data_size = VOICE_AVATAR_BYTES,
    .data = NULL,
};

static lv_obj_t *s_view;
static lv_obj_t *s_card;
static lv_obj_t *s_avatar_img;
static lv_obj_t *s_wave_bars[6];
static lv_obj_t *s_title_lbl;
static lv_obj_t *s_summary_lbl;
static lv_obj_t *s_tts_warn_lbl;
static lv_obj_t *s_confirm_row;
static lv_obj_t *s_ptt_btn;
static lv_obj_t *s_ptt_lbl;
static lv_obj_t *s_mode_hint;
static lv_obj_t *s_lang_btn;
static lv_obj_t *s_lang_lbl;
static lv_timer_t *s_timer;

static bool s_ptt_held;
static uint32_t s_last_seq = UINT32_MAX;
static uint32_t s_anim_phase;

static void make_static_nonclickable(lv_obj_t *obj)
{
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
}

static void render_avatar_frame(uint16_t frame_idx)
{
    if (s_avatar_buf == NULL || s_avatar_img == NULL || frame_idx == s_rendered_frame) {
        return;
    }

    const uint8_t *comp_ptr = NULL;
    uint32_t comp_size = 0U;
    uint32_t raw_size = 0U;
    if (!xiaoxiaxia_pack_get_frame(xiaoxiaxia_pack_start, s_pack_size,
                                   frame_idx, &comp_ptr, &comp_size, &raw_size)) {
        return;
    }

    uint16_t *scratch = (uint16_t *)heap_caps_malloc(XIAOXIAXIA_FRAME_BYTES,
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (scratch == NULL) {
        return;
    }

    uLongf dst_len = (uLongf)XIAOXIAXIA_FRAME_BYTES;
    int rc = uncompress((Bytef *)scratch, &dst_len,
                        (const Bytef *)comp_ptr, (uLong)comp_size);
    if (rc == Z_OK && dst_len == (uLongf)raw_size) {
        const uint32_t src_w = XIAOXIAXIA_FRAME_W;
        const uint32_t src_h = XIAOXIAXIA_FRAME_H;
        for (uint32_t y = 0; y < VOICE_AVATAR_SIZE; y++) {
            uint32_t sy0 = (y * src_h) / VOICE_AVATAR_SIZE;
            uint32_t sy1 = (sy0 + 1U < src_h) ? (sy0 + 1U) : sy0;
            const uint16_t *r0 = scratch + (size_t)sy0 * src_w;
            const uint16_t *r1 = scratch + (size_t)sy1 * src_w;
            uint16_t *dst = s_avatar_buf + (size_t)y * VOICE_AVATAR_SIZE;
            for (uint32_t x = 0; x < VOICE_AVATAR_SIZE; x++) {
                uint32_t sx0 = (x * src_w) / VOICE_AVATAR_SIZE;
                uint32_t sx1 = (sx0 + 1U < src_w) ? (sx0 + 1U) : sx0;
                uint16_t p00 = r0[sx0];
                uint16_t p01 = r0[sx1];
                uint16_t p10 = r1[sx0];
                uint16_t p11 = r1[sx1];
                uint32_t r = (((p00 >> 11) & 0x1FU) + ((p01 >> 11) & 0x1FU) +
                              ((p10 >> 11) & 0x1FU) + ((p11 >> 11) & 0x1FU)) >> 2;
                uint32_t g = (((p00 >> 5) & 0x3FU) + ((p01 >> 5) & 0x3FU) +
                              ((p10 >> 5) & 0x3FU) + ((p11 >> 5) & 0x3FU)) >> 2;
                uint32_t b = ((p00 & 0x1FU) + (p01 & 0x1FU) +
                              (p10 & 0x1FU) + (p11 & 0x1FU)) >> 2;
                dst[x] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
        s_rendered_frame = frame_idx;
        lv_obj_invalidate(s_avatar_img);
    }

    free(scratch);
}

static uint16_t target_frame_for_state(voice_state_t state, uint32_t phase)
{
    switch (state) {
    case VOICE_STATE_LISTENING:
        return 1U;
    case VOICE_STATE_THINKING:
        return (uint16_t)(6U + ((phase / 4U) % 3U));
    case VOICE_STATE_SPEAKING:
        return (uint16_t)(2U + ((phase / 3U) % 4U));
    case VOICE_STATE_SUCCESS:
        return 3U;
    case VOICE_STATE_ERROR:
        return 19U;
    case VOICE_STATE_IDLE:
    default:
        return 0U;
    }
}

static void update_wave_bars(const voice_snapshot_t *snap, uint32_t phase)
{
    if (assistant_ui_is_text_mode()) {
        for (int i = 0; i < 6; i++) {
            lv_obj_set_hidden(s_wave_bars[i], true);
        }
        return;
    }

    bool show_waves = (snap->state == VOICE_STATE_LISTENING ||
                       snap->state == VOICE_STATE_SPEAKING ||
                       snap->state == VOICE_STATE_THINKING);
    for (int i = 0; i < 6; i++) {
        lv_obj_set_hidden(s_wave_bars[i], !show_waves);
        if (!show_waves) {
            continue;
        }
        int32_t h = 14;
        if (snap->state == VOICE_STATE_LISTENING) {
            int32_t level = (int32_t)(snap->live_rms / 140U);
            if (level > 32) {
                level = 32;
            }
            int32_t jitter = (int32_t)(((phase + (uint32_t)i * 2U) % 4U) * 4U);
            h = 12 + level + jitter;
        } else if (snap->state == VOICE_STATE_SPEAKING) {
            h = 16 + (int32_t)(((phase + (uint32_t)i) % 5U) * 7U);
        } else {
            /* THINKING：低幅均匀呼吸光条 */
            h = 8 + (int32_t)(((phase / 2U + (uint32_t)i) % 3U) * 4U);
        }
        lv_obj_set_height(s_wave_bars[i], h);
    }
}

static void apply_ptt_style(voice_state_t state)
{
    if (assistant_ui_is_text_mode()) {
        /* V1 文字模式不提供麦克风交互，按钮与声波均隐藏 */
        lv_obj_set_hidden(s_ptt_btn, true);
        lv_obj_set_hidden(s_mode_hint, false);
        return;
    }

    if (state == VOICE_STATE_THINKING) {
        lv_obj_set_hidden(s_ptt_btn, true);
        return;
    }

    lv_obj_set_hidden(s_ptt_btn, false);
    lv_obj_set_size(s_ptt_btn, 272, 76);
    lv_obj_set_style_radius(s_ptt_btn, 40, LV_PART_MAIN);
    if (state == VOICE_STATE_LISTENING) {
        lv_obj_set_style_bg_color(s_ptt_btn, lv_color_hex(0xD92B34), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_ptt_btn, lv_color_hex(0xFF7B82), LV_PART_MAIN);
        lv_label_set_text(s_ptt_lbl, "松开提交");
    } else if (state == VOICE_STATE_SPEAKING || state == VOICE_STATE_SUCCESS) {
        lv_obj_set_style_bg_color(s_ptt_btn, lv_color_hex(0x1D2A38), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_ptt_btn, lv_color_hex(0x6ED3C5), LV_PART_MAIN);
        lv_label_set_text(s_ptt_lbl, "按住打断");
    } else if (state == VOICE_STATE_ERROR) {
        lv_obj_set_style_bg_color(s_ptt_btn, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_ptt_btn, lv_color_hex(0xFF6B70), LV_PART_MAIN);
        lv_label_set_text(s_ptt_lbl, "按住重试");
    } else {
        lv_obj_set_style_bg_color(s_ptt_btn, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
        lv_obj_set_style_border_color(s_ptt_btn, lv_color_hex(0xFF5A60), LV_PART_MAIN);
        lv_label_set_text(s_ptt_lbl, "按住说话");
    }
}

static void sync_voice_ui(bool force)
{
    assistant_ui_tick();

    voice_snapshot_t snap;
    assistant_ui_get_snapshot(&snap);

    render_avatar_frame(target_frame_for_state(snap.state, s_anim_phase));
    update_wave_bars(&snap, s_anim_phase);
    s_anim_phase++;

    if (!force && snap.state_seq == s_last_seq) {
        return;
    }
    s_last_seq = snap.state_seq;

    lv_label_set_text(s_title_lbl, snap.display_title);
    uint32_t title_hex = UI_THEME_COLOR_TEXT_PRIMARY;
    if (snap.state == VOICE_STATE_LISTENING || snap.state == VOICE_STATE_THINKING) {
        title_hex = UI_THEME_COLOR_ACCENT_CYAN;
    } else if (snap.state == VOICE_STATE_SUCCESS) {
        title_hex = UI_THEME_COLOR_MARKET_GREEN;
    } else if (snap.state == VOICE_STATE_ERROR) {
        title_hex = UI_THEME_COLOR_AMBER;
    }
    lv_obj_set_style_text_color(s_title_lbl, lv_color_hex(title_hex), LV_PART_MAIN);

    lv_label_set_text(s_summary_lbl, snap.display_summary);
    lv_obj_set_hidden(s_tts_warn_lbl, !snap.tts_failed);
    lv_obj_set_hidden(s_confirm_row, !snap.has_pending_action);

    apply_ptt_style(snap.state);
    if (snap.tts_failed && snap.state == VOICE_STATE_SUCCESS) {
        /* TTS 失败时并没有在播报，按钮不应显示“按住打断” */
        lv_label_set_text(s_ptt_lbl, "按住说话");
    }
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    sync_voice_ui(false);
}

/* ------------------------------------------------------------------ */
/* 事件回调                                                            */
/* ------------------------------------------------------------------ */

static void ptt_event_cb(lv_event_t *e)
{
    if (assistant_ui_is_text_mode()) {
        return;
    }

    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_ptt_held = true;
        ui_gesture_set_locked(true);
        assistant_ui_ptt_press();
        sync_voice_ui(true);
    } else if (code == LV_EVENT_RELEASED) {
        if (s_ptt_held) {
            s_ptt_held = false;
            ui_gesture_set_locked(false);
            assistant_ui_ptt_release();
            sync_voice_ui(true);
        }
    } else if (code == LV_EVENT_PRESS_LOST) {
        if (s_ptt_held) {
            s_ptt_held = false;
            ui_gesture_set_locked(false);
            assistant_ui_ptt_cancel();
            sync_voice_ui(true);
        }
    }
}

static void confirm_accept_cb(lv_event_t *e)
{
    (void)e;
    voice_service_confirm_pending_action(true);
    sync_voice_ui(true);
}

static void confirm_reject_cb(lv_event_t *e)
{
    (void)e;
    voice_service_confirm_pending_action(false);
    sync_voice_ui(true);
}

static lv_obj_t *make_small_pill_btn(lv_obj_t *parent,
                                     int32_t w,
                                     uint32_t bg_hex,
                                     uint32_t border_hex,
                                     const char *txt,
                                     lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, 64);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(border_hex), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 22, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(lbl);
    return btn;
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

static void lang_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    app_settings_t s;
    settings_store_get(&s);
    uint8_t next = (s.voice_lang == 0U) ? 1U : 0U;
    if (settings_store_save_voice_lang(next) != ESP_OK) {
        ESP_LOGW("ui_voice", "语音语言保存失败");
        return;
    }
    chat_set_language(next == 1U ? CHAT_LANG_MANDARIN : CHAT_LANG_CANTONESE);
    if (s_lang_lbl != NULL) {
        lv_label_set_text(s_lang_lbl, next == 1U ? "国语" : "粤语");
    }
}

void ui_voice_init(lv_obj_t *parent)
{
    if (s_view != NULL) {
        return;
    }

    s_pack_size = (size_t)(xiaoxiaxia_pack_end - xiaoxiaxia_pack_start);
    if (!xiaoxiaxia_pack_validate(xiaoxiaxia_pack_start, s_pack_size, NULL)) {
        ESP_LOGW(TAG, "笑虾虾资源包无效，语音头像降级为空白占位");
    } else {
        s_avatar_buf = (uint16_t *)heap_caps_malloc(VOICE_AVATAR_BYTES,
                                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_avatar_buf != NULL) {
            s_avatar_dsc.data = (const uint8_t *)s_avatar_buf;
        }
    }

    s_view = lv_obj_create(parent);
    make_static_nonclickable(s_view);
    lv_obj_set_size(s_view, VOICE_VIEW_SIZE, VOICE_VIEW_SIZE);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_view, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_view, 0, LV_PART_MAIN);

    s_card = lv_obj_create(s_view);
    make_static_nonclickable(s_card);
    lv_obj_set_size(s_card, VOICE_CARD_SIZE, VOICE_CARD_SIZE);
    lv_obj_center(s_card);
    lv_obj_set_style_bg_color(s_card, lv_color_hex(0x131E29), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(s_card, lv_color_hex(0x0B121A), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(s_card, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_card, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(s_card, 44, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_card, 22, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_card, 18, LV_PART_MAIN);

    /* 顶部笑虾虾化身与两侧声波条 */
    lv_obj_t *hero_row = lv_obj_create(s_card);
    lv_obj_remove_style_all(hero_row);
    make_static_nonclickable(hero_row);
    lv_obj_set_size(hero_row, 320, 162);
    lv_obj_align(hero_row, LV_ALIGN_TOP_MID, 0, 0);

    lv_obj_t *avatar_frame = lv_obj_create(hero_row);
    make_static_nonclickable(avatar_frame);
    lv_obj_set_size(avatar_frame, 162, 162);
    lv_obj_center(avatar_frame);
    lv_obj_set_style_bg_color(avatar_frame, lv_color_hex(UI_THEME_COLOR_BG_OLED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(avatar_frame, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(avatar_frame, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(avatar_frame, lv_color_hex(0x223648), LV_PART_MAIN);
    lv_obj_set_style_radius(avatar_frame, 81, LV_PART_MAIN);
    lv_obj_set_style_pad_all(avatar_frame, 0, LV_PART_MAIN);
    lv_obj_set_style_clip_corner(avatar_frame, true, LV_PART_MAIN);

    s_avatar_img = lv_image_create(avatar_frame);
    make_static_nonclickable(s_avatar_img);
    if (s_avatar_buf != NULL) {
        lv_image_set_src(s_avatar_img, &s_avatar_dsc);
    }
    lv_obj_set_size(s_avatar_img, VOICE_AVATAR_SIZE, VOICE_AVATAR_SIZE);
    lv_obj_center(s_avatar_img);

    const int32_t bar_x[6] = { 26, 40, 54, 260, 274, 288 };
    for (int i = 0; i < 6; i++) {
        s_wave_bars[i] = lv_obj_create(hero_row);
        lv_obj_remove_style_all(s_wave_bars[i]);
        make_static_nonclickable(s_wave_bars[i]);
        lv_obj_set_size(s_wave_bars[i], 6, 18);
        lv_obj_set_style_radius(s_wave_bars[i], 3, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_wave_bars[i], lv_color_hex(UI_THEME_COLOR_ACCENT_CYAN), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_wave_bars[i], LV_OPA_80, LV_PART_MAIN);
        lv_obj_align(s_wave_bars[i], LV_ALIGN_LEFT_MID, bar_x[i], 0);
        lv_obj_set_hidden(s_wave_bars[i], true);
    }

    /* 中部状态标题（36px SemiBold）与 30px Medium 结构化摘要 */
    s_title_lbl = lv_label_create(s_card);
    lv_label_set_text(s_title_lbl, "笑虾虾");
    lv_obj_set_style_text_font(s_title_lbl, ui_theme_font_page_title(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_title_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_width(s_title_lbl, 416);
    lv_obj_set_style_text_align(s_title_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(s_title_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_title_lbl, LV_ALIGN_TOP_MID, 0, 166);
    make_static_nonclickable(s_title_lbl);

    s_summary_lbl = lv_label_create(s_card);
    lv_label_set_text(s_summary_lbl, "按住说话");
    /*
     * 使用 22px 全量 GB2312 字体：24/30/32/36px 仅含静态 UI 字符子集，
     * 模型返回的任意汉字会回退到小字号，造成同一段文字大小不一。
     */
    lv_obj_set_style_text_font(s_summary_lbl, ui_theme_font_meta(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_summary_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_set_width(s_summary_lbl, 412);
    lv_obj_set_style_max_height(s_summary_lbl, 96, LV_PART_MAIN);
    lv_obj_set_style_text_align(s_summary_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(s_summary_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_summary_lbl, LV_ALIGN_TOP_MID, 0, 210);
    make_static_nonclickable(s_summary_lbl);

    s_tts_warn_lbl = lv_label_create(s_card);
    lv_label_set_text(s_tts_warn_lbl, "语音播报不可用");
    lv_obj_set_style_text_font(s_tts_warn_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_tts_warn_lbl, lv_color_hex(UI_THEME_COLOR_AMBER), LV_PART_MAIN);
    lv_obj_align(s_tts_warn_lbl, LV_ALIGN_TOP_MID, 0, 304);
    lv_obj_set_hidden(s_tts_warn_lbl, true);
    make_static_nonclickable(s_tts_warn_lbl);

    /* 待确认白名单动作操作行（64px 高大按钮） */
    s_confirm_row = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_confirm_row);
    lv_obj_set_scrollable(s_confirm_row, false);
    lv_obj_set_size(s_confirm_row, 312, 64);
    lv_obj_align(s_confirm_row, LV_ALIGN_TOP_MID, 0, 282);
    lv_obj_set_flex_flow(s_confirm_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_confirm_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    make_small_pill_btn(s_confirm_row, 148, 0x1E3A34, 0x4DC496, "确认", confirm_accept_cb);
    make_small_pill_btn(s_confirm_row, 148, 0x1E262E, 0x3A4754, "取消", confirm_reject_cb);
    lv_obj_set_hidden(s_confirm_row, true);

    /* 底部超大按住说话 / 打断热区（272×80 px） */
    s_ptt_btn = lv_button_create(s_card);
    lv_obj_set_size(s_ptt_btn, 272, 76);
    lv_obj_align(s_ptt_btn, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(s_ptt_btn, lv_color_hex(UI_THEME_COLOR_BRAND_RED), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ptt_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_ptt_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_ptt_btn, lv_color_hex(0xFF5A60), LV_PART_MAIN);
    lv_obj_set_style_radius(s_ptt_btn, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(s_ptt_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(s_ptt_btn, ptt_event_cb, LV_EVENT_ALL, NULL);

    s_ptt_lbl = lv_label_create(s_ptt_btn);
    lv_label_set_text(s_ptt_lbl, "按住说话");
    lv_obj_set_style_text_font(s_ptt_lbl, ui_theme_font_label(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_ptt_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_PRIMARY), LV_PART_MAIN);
    lv_obj_center(s_ptt_lbl);

    /* 右上角语言切换：粤语 / 国语（默认粤语） */
    s_lang_btn = lv_button_create(s_card);
    lv_obj_set_size(s_lang_btn, 78, 34);
    lv_obj_align(s_lang_btn, LV_ALIGN_TOP_RIGHT, -16, 12);
    lv_obj_set_style_bg_color(s_lang_btn, lv_color_hex(UI_THEME_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_lang_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_lang_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_lang_btn, lv_color_hex(UI_THEME_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(s_lang_btn, 17, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_lang_btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(s_lang_btn, lang_btn_cb, LV_EVENT_CLICKED, NULL);

    s_lang_lbl = lv_label_create(s_lang_btn);
    lv_label_set_text(s_lang_lbl, chat_get_language() == CHAT_LANG_MANDARIN ? "国语" : "粤语");
    lv_obj_set_style_text_font(s_lang_lbl, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_lang_lbl, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_center(s_lang_lbl);
    /* 粤语 TTS 暂不可用（实测按国语发音），先隐藏语言切换 */
    lv_obj_set_hidden(s_lang_btn, true);

    /* V1 文字模式提示（仅在 CONFIG_ANYUE_CHAT_V1 下显示） */
    s_mode_hint = lv_label_create(s_card);
    lv_label_set_text(s_mode_hint, "V1 文字测试 · 串口 chat.send <问题>");
    lv_obj_set_style_text_font(s_mode_hint, ui_theme_font_sub(), LV_PART_MAIN);
    lv_obj_set_style_text_color(s_mode_hint, lv_color_hex(UI_THEME_COLOR_TEXT_MUTED), LV_PART_MAIN);
    lv_obj_set_width(s_mode_hint, 412);
    lv_obj_set_style_text_align(s_mode_hint, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_mode_hint, LV_ALIGN_BOTTOM_MID, 0, -22);
    lv_obj_set_hidden(s_mode_hint, !assistant_ui_is_text_mode());
    make_static_nonclickable(s_mode_hint);

    sync_voice_ui(true);

    s_timer = lv_timer_create(timer_cb, VOICE_TICK_MS, NULL);
    lv_timer_pause(s_timer);

    ESP_LOGI(TAG, "笑虾虾语音助手视图已创建（PSRAM 头像缓冲 %u B）",
             (unsigned)(s_avatar_buf != NULL ? VOICE_AVATAR_BYTES : 0U));
}

void ui_voice_set_active(bool active)
{
    if (s_view == NULL || s_timer == NULL) {
        return;
    }

    if (active) {
        assistant_ui_on_enter();
        sync_voice_ui(true);
        lv_timer_resume(s_timer);
    } else {
        lv_timer_pause(s_timer);
        if (s_ptt_held) {
            s_ptt_held = false;
            ui_gesture_set_locked(false);
        }
        assistant_ui_on_leave();
        sync_voice_ui(true);
    }
}
