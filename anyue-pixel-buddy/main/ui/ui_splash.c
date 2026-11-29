#include "ui_splash.h"
#include <stddef.h>
#include "lvgl.h"
#include "assets/img_company_logo.h"
#include "power_manager.h"

#define SPLASH_SCREEN_SIZE      480
#define LOGO_CARD_W             364
#define LOGO_CARD_H             182
#define LOGO_CARD_X             ((SPLASH_SCREEN_SIZE - LOGO_CARD_W) / 2)
#define LOGO_CARD_FINAL_Y       (((SPLASH_SCREEN_SIZE - LOGO_CARD_H) / 2) - 18)
#define LOGO_CARD_START_Y       (LOGO_CARD_FINAL_Y + 26)
#define LOGO_CARD_SINK_Y        (LOGO_CARD_FINAL_Y + 12)

#define BOOT_EMERGE_MS          750U
#define BOOT_HOLD_MS            1000U
#define BOOT_FADEOUT_MS         450U

#define SHUTDOWN_FADEIN_MS      280U
#define SHUTDOWN_HOLD_MS        300U
#define SHUTDOWN_FADEOUT_MS     1450U

typedef struct {
    lv_obj_t *card;
    lv_obj_t *accent;
    lv_obj_t *subtitle;
} splash_brand_views_t;

static lv_obj_t *s_boot_overlay = NULL;
static splash_brand_views_t s_boot_views = {0};

static lv_obj_t *s_shutdown_backdrop = NULL;
static lv_obj_t *s_shutdown_stage = NULL;
static splash_brand_views_t s_shutdown_views = {0};

static bool s_shutdown_active = false;
static ui_splash_done_cb_t s_done_cb = NULL;
static void *s_done_user_data = NULL;

static void anim_set_y_cb(void *var, int32_t val)
{
    lv_obj_set_y((lv_obj_t *)var, val);
}

static void anim_set_layered_opa_cb(void *var, int32_t val)
{
    lv_obj_set_style_opa_layered((lv_obj_t *)var, (lv_opa_t)val, LV_PART_MAIN);
}

static void anim_set_bg_opa_cb(void *var, int32_t val)
{
    lv_obj_set_style_bg_opa((lv_obj_t *)var, (lv_opa_t)val, LV_PART_MAIN);
}

static void anim_set_text_opa_cb(void *var, int32_t val)
{
    lv_obj_set_style_text_opa((lv_obj_t *)var, (lv_opa_t)val, LV_PART_MAIN);
}

static void start_anim(void *var, lv_anim_exec_xcb_t exec_cb,
                       int32_t start, int32_t end,
                       uint32_t duration_ms, uint32_t delay_ms,
                       lv_anim_path_cb_t path_cb,
                       lv_anim_completed_cb_t completed_cb)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, var);
    lv_anim_set_exec_cb(&a, exec_cb);
    lv_anim_set_values(&a, start, end);
    lv_anim_set_duration(&a, duration_ms);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_path_cb(&a, path_cb);
    if (completed_cb != NULL) {
        lv_anim_set_completed_cb(&a, completed_cb);
    }
    lv_anim_start(&a);
}

static void delete_brand_anims(const splash_brand_views_t *views)
{
    if (views->card != NULL) {
        lv_anim_delete(views->card, NULL);
    }
    if (views->accent != NULL) {
        lv_anim_delete(views->accent, NULL);
    }
    if (views->subtitle != NULL) {
        lv_anim_delete(views->subtitle, NULL);
    }
}

static splash_brand_views_t create_brand_stage(lv_obj_t *parent, const char *subtitle_text)
{
    splash_brand_views_t views = {0};

    // 居中白色圆角品牌卡片，完整保留官方 Logo 原图黑字与红弧配色
    views.card = lv_obj_create(parent);
    lv_obj_set_scrollable(views.card, false);
    lv_obj_set_size(views.card, LOGO_CARD_W, LOGO_CARD_H);
    lv_obj_set_pos(views.card, LOGO_CARD_X, LOGO_CARD_FINAL_Y);
    lv_obj_set_style_radius(views.card, 24, LV_PART_MAIN);
    lv_obj_set_style_bg_color(views.card, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(views.card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(views.card, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(views.card, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
    lv_obj_set_style_shadow_width(views.card, 24, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(views.card, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(views.card, LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_pad_all(views.card, 0, LV_PART_MAIN);

    lv_obj_t *logo_img = lv_image_create(views.card);
    lv_image_set_src(logo_img, &img_company_logo);
    lv_obj_center(logo_img);

    // 品牌红点缀条
    views.accent = lv_obj_create(parent);
    lv_obj_set_scrollable(views.accent, false);
    lv_obj_set_size(views.accent, 48, 3);
    lv_obj_align(views.accent, LV_ALIGN_CENTER, 0, 94);
    lv_obj_set_style_radius(views.accent, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(views.accent, lv_color_hex(0xD92B2B), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(views.accent, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(views.accent, 0, LV_PART_MAIN);

    // 底部简洁英文标语（匹配当前 sdkconfig 已启用的 Montserrat 字体）
    views.subtitle = lv_label_create(parent);
    lv_label_set_text(views.subtitle, subtitle_text);
    lv_obj_set_style_text_font(views.subtitle, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(views.subtitle, lv_color_hex(0x94A3B8), LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(views.subtitle, 2, LV_PART_MAIN);
    lv_obj_align(views.subtitle, LV_ALIGN_CENTER, 0, 118);

    return views;
}

static lv_obj_t *create_fullscreen_layer(lv_obj_t *parent, uint32_t hex_color, lv_opa_t bg_opa)
{
    lv_obj_t *layer = lv_obj_create(parent);
    lv_obj_set_scrollable(layer, false);
    lv_obj_add_flag(layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(layer, SPLASH_SCREEN_SIZE, SPLASH_SCREEN_SIZE);
    lv_obj_set_pos(layer, 0, 0);
    lv_obj_set_style_radius(layer, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(layer, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(layer, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(layer, lv_color_hex(hex_color), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(layer, bg_opa, LV_PART_MAIN);
    return layer;
}

static void boot_fadeout_done_cb(lv_anim_t *a)
{
    (void)a;
    delete_brand_anims(&s_boot_views);
    if (s_boot_overlay != NULL) {
        lv_obj_delete_async(s_boot_overlay);
        s_boot_overlay = NULL;
    }
    s_boot_views = (splash_brand_views_t){0};
    power_manager_set_timeout_inhibited(false);
}

static void shutdown_fadeout_done_cb(lv_anim_t *a)
{
    (void)a;
    s_shutdown_active = false;
    ui_splash_done_cb_t cb = s_done_cb;
    void *ud = s_done_user_data;
    s_done_cb = NULL;
    s_done_user_data = NULL;
    if (cb != NULL) {
        cb(ud);
    }
}

static void cleanup_boot_overlay(void)
{
    delete_brand_anims(&s_boot_views);
    s_boot_views = (splash_brand_views_t){0};
    if (s_boot_overlay != NULL) {
        lv_anim_delete(s_boot_overlay, NULL);
        lv_obj_delete(s_boot_overlay);
        s_boot_overlay = NULL;
    }
}

void ui_splash_play_boot(void)
{
    if (s_shutdown_active) {
        return;
    }

    cleanup_boot_overlay();
    power_manager_set_timeout_inhibited(true);

    lv_obj_t *scr = lv_screen_active();
    s_boot_overlay = create_fullscreen_layer(scr, 0x0B162C, LV_OPA_COVER);
    lv_obj_set_style_opa_layered(s_boot_overlay, LV_OPA_COVER, LV_PART_MAIN);

    s_boot_views = create_brand_stage(s_boot_overlay, "ANYUE PIXEL BUDDY");

    // 初始状态：品牌卡片略微下沉且完全透明，随后动态上浮并渐显
    lv_obj_set_style_opa_layered(s_boot_views.card, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_y(s_boot_views.card, LOGO_CARD_START_Y);
    lv_obj_set_style_bg_opa(s_boot_views.accent, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_text_opa(s_boot_views.subtitle, LV_OPA_TRANSP, LV_PART_MAIN);

    start_anim(s_boot_views.card, anim_set_layered_opa_cb,
               LV_OPA_TRANSP, LV_OPA_COVER,
               BOOT_EMERGE_MS, 0,
               lv_anim_path_ease_out, NULL);

    start_anim(s_boot_views.card, anim_set_y_cb,
               LOGO_CARD_START_Y, LOGO_CARD_FINAL_Y,
               BOOT_EMERGE_MS, 0,
               lv_anim_path_ease_out, NULL);

    start_anim(s_boot_views.accent, anim_set_bg_opa_cb,
               LV_OPA_TRANSP, LV_OPA_COVER,
               500U, 250U,
               lv_anim_path_ease_out, NULL);

    start_anim(s_boot_views.subtitle, anim_set_text_opa_cb,
               LV_OPA_TRANSP, LV_OPA_COVER,
               500U, 300U,
               lv_anim_path_ease_out, NULL);

    // 停留后整体淡出，平滑过渡到主界面
    start_anim(s_boot_overlay, anim_set_layered_opa_cb,
               LV_OPA_COVER, LV_OPA_TRANSP,
               BOOT_FADEOUT_MS, BOOT_EMERGE_MS + BOOT_HOLD_MS,
               lv_anim_path_ease_in_out, boot_fadeout_done_cb);
}

void ui_splash_play_shutdown(ui_splash_done_cb_t done_cb, void *user_data)
{
    if (s_shutdown_active) {
        return;
    }

    cleanup_boot_overlay();
    delete_brand_anims(&s_shutdown_views);
    s_shutdown_views = (splash_brand_views_t){0};
    if (s_shutdown_stage != NULL) {
        lv_anim_delete(s_shutdown_stage, NULL);
        s_shutdown_stage = NULL;
    }
    if (s_shutdown_backdrop != NULL) {
        lv_anim_delete(s_shutdown_backdrop, NULL);
        lv_obj_delete(s_shutdown_backdrop);
        s_shutdown_backdrop = NULL;
    }

    s_shutdown_active = true;
    s_done_cb = done_cb;
    s_done_user_data = user_data;

    lv_obj_t *scr = lv_screen_active();

    // 纯黑底板：关机结束时保持纯黑 AMOLED 背景，避免主界面重新闪出
    s_shutdown_backdrop = create_fullscreen_layer(scr, 0x000000, LV_OPA_TRANSP);

    // 深海蓝品牌舞台：先快速切入覆盖当前界面，再整体慢慢隐去融入纯黑
    s_shutdown_stage = create_fullscreen_layer(s_shutdown_backdrop, 0x0B162C, LV_OPA_COVER);
    lv_obj_set_style_opa_layered(s_shutdown_stage, LV_OPA_TRANSP, LV_PART_MAIN);

    s_shutdown_views = create_brand_stage(s_shutdown_stage, "SHUTTING DOWN...");

    // 阶段一：快速切入显示品牌 Logo 关机画面
    start_anim(s_shutdown_backdrop, anim_set_bg_opa_cb,
               LV_OPA_TRANSP, LV_OPA_COVER,
               SHUTDOWN_FADEIN_MS, 0,
               lv_anim_path_ease_out, NULL);

    start_anim(s_shutdown_stage, anim_set_layered_opa_cb,
               LV_OPA_TRANSP, LV_OPA_COVER,
               SHUTDOWN_FADEIN_MS, 0,
               lv_anim_path_ease_out, NULL);

    // 阶段二：短暂定格后，整体慢慢隐去并轻微下沉直至纯黑
    uint32_t fadeout_delay = SHUTDOWN_FADEIN_MS + SHUTDOWN_HOLD_MS;
    start_anim(s_shutdown_views.card, anim_set_y_cb,
               LOGO_CARD_FINAL_Y, LOGO_CARD_SINK_Y,
               SHUTDOWN_FADEOUT_MS, fadeout_delay,
               lv_anim_path_ease_in_out, NULL);

    start_anim(s_shutdown_stage, anim_set_layered_opa_cb,
               LV_OPA_COVER, LV_OPA_TRANSP,
               SHUTDOWN_FADEOUT_MS, fadeout_delay,
               lv_anim_path_ease_in_out, shutdown_fadeout_done_cb);
}

bool ui_splash_is_active(void)
{
    return (s_boot_overlay != NULL) || s_shutdown_active;
}
