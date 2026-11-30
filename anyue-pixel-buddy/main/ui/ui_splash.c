/*
 * 悦先行 + 广州安粤 品牌开/关机动画
 *
 * 视觉素材来自 yuexianxing_anyue_pack_v2 原始 lockup 位图，经
 * tools/gen_brand_assets.py 拆分为 A8 掩码资源，运行时用 image_recolor
 * 上色，因此字形、比例、公司名版式与红弧形状均与官方 v2 素材一致。
 *
 * 渲染约束：
 *  - 不使用 opa_layered（全屏图层会申请约 460 KB 缓冲），
 *    改用逐对象 image_opa 与背景 bg_opa/bg_color 实现淡入淡出。
 *  - 全部动画由 LVGL 原生 lv_anim 驱动，无阻塞延时，不占用 UI 任务。
 *  - LVGL 9 在启动动画时会移除“同对象 + 同 exec_cb”的既有动画
 *    （lv_anim.c: remove_concurrent_anims），因此同一属性在同一阶段内
 *    只允许存在一条动画；开机淡出改为在最后一个字形淡入完成后链式启动，
 *    关机纯黑保持阶段通过独立 noop 回调计时，避免争用 backdrop 的 exec_cb。
 */

#include "ui_splash.h"

#include <stddef.h>

#include "esp_log.h"
#include "lvgl.h"

#include "assets/img_brand_logo.h"
#include "power_manager.h"

static const char *TAG = "ui_splash";

#define SPLASH_SCREEN_SIZE      480
#define GLYPH_COUNT             3
#define COMPANY_COUNT           4

/* 高光扫过区域：覆盖红弧、「悦先行」与「广州安粤」的整体包围盒 */
#define GLINT_AREA_X            BRAND_LOCKUP_X
#define GLINT_AREA_Y            BRAND_LOCKUP_Y
#define GLINT_AREA_W            BRAND_LOCKUP_W
#define GLINT_AREA_H            BRAND_LOCKUP_H
#define GLINT_SWEEP_OPA         LV_OPA_50

/* ---------------- 开机时间轴（合计 4200 ms） ---------------- */
#define BOOT_BG_IN_MS           250U    /* 0.00–0.25 s 背景由纯黑渐入 #0B1620 */
#define BOOT_ARC_DELAY_MS       250U
#define BOOT_ARC_MS             800U    /* 0.25–1.05 s 红弧自左向右扫出 */
#define BOOT_GLYPH_DELAY_MS     550U
#define BOOT_GLYPH_STEP_MS      200U    /* 0.55–1.55 s 悦/先/行 依次上浮 */
#define BOOT_GLYPH_MS           600U
#define BOOT_GLYPH_RISE_PX      16
#define BOOT_COMPANY_DELAY_MS   1350U
#define BOOT_COMPANY_STEP_MS    100U    /* 1.35–2.15 s 广/州/安/粤 依次浮现 */
#define BOOT_COMPANY_MS         500U
#define BOOT_COMPANY_RISE_PX    10
#define BOOT_GLINT_DELAY_MS     1950U
#define BOOT_GLINT_MS           850U    /* 1.95–2.80 s 薄荷绿高光掠过 Logo + 公司名 */
#define BOOT_FADE_DELAY_MS      3450U
#define BOOT_FADE_MS            750U    /* 3.45–4.20 s 整体平稳淡出至主界面 */

/* ---------------- 关机时间轴（合计 3900 ms） ---------------- */
#define SHUT_BG_IN_MS           300U    /* 0.00–0.30 s 切入品牌深色舞台（定格至 0.35 s） */
#define SHUT_COMPANY_DELAY_MS   350U
#define SHUT_COMPANY_STEP_MS    100U    /* 0.35–1.35 s 粤/安/州/广 倒序下沉隐去 */
#define SHUT_COMPANY_MS         700U
#define SHUT_COMPANY_SINK_PX    7
#define SHUT_GLYPH_DELAY_MS     750U
#define SHUT_GLYPH_STEP_MS      200U    /* 0.75–2.15 s 行/先/悦 倒序下沉隐去 */
#define SHUT_GLYPH_MS           1000U
#define SHUT_GLYPH_SINK_PX      9
#define SHUT_ARC_DELAY_MS       1600U
#define SHUT_ARC_MS             900U    /* 1.60–2.50 s 红弧自右向左收回 */
#define SHUT_ARC_FADE_DELAY_MS  2400U
#define SHUT_ARC_FADE_MS        100U    /* 末尾 100 ms 隐藏最后 1 px 裁切边 */
#define SHUT_BG_DIM_DELAY_MS    2500U
#define SHUT_BG_DIM_MS          700U    /* 2.50–3.20 s 底色渐暗至纯黑 */
#define SHUT_BLACK_HOLD_MS      700U    /* 3.20–3.90 s 纯黑定格等待断电 */

/* 最后一个公司名字形淡入完成的时刻，开机淡出由此链式启动 */
#define BOOT_GLYPH_LAST_DONE_MS \
    (BOOT_GLYPH_DELAY_MS + (GLYPH_COUNT - 1U) * BOOT_GLYPH_STEP_MS + BOOT_GLYPH_MS)
#define BOOT_COMPANY_LAST_DONE_MS \
    (BOOT_COMPANY_DELAY_MS + (COMPANY_COUNT - 1U) * BOOT_COMPANY_STEP_MS + BOOT_COMPANY_MS)
#define BOOT_FADE_CHAIN_DELAY_MS (BOOT_FADE_DELAY_MS - BOOT_COMPANY_LAST_DONE_MS)

/* 时间轴必须与 v2 品牌规范一致，编译期强制校验 */
_Static_assert(BOOT_FADE_DELAY_MS + BOOT_FADE_MS == 4200U, "开机动画总时长必须为 4.2 s");
_Static_assert(BOOT_COMPANY_LAST_DONE_MS > BOOT_GLYPH_LAST_DONE_MS, "公司名淡入应晚于主字形完成");
_Static_assert(BOOT_FADE_CHAIN_DELAY_MS > 0, "开机淡出必须晚于全部字形淡入完成");
_Static_assert(BOOT_FADE_DELAY_MS >= BOOT_GLINT_DELAY_MS + BOOT_GLINT_MS, "开机淡出必须晚于高光扫过完成");
_Static_assert(SHUT_BG_DIM_DELAY_MS + SHUT_BG_DIM_MS + SHUT_BLACK_HOLD_MS == 3900U, "关机动画总时长必须为 3.9 s");

typedef struct {
    lv_obj_t *backdrop;                 /* 全屏舞台（深色/纯黑） */
    lv_obj_t *arc_clip;                 /* 红弧裁剪容器，宽度变化形成“绘制”效果 */
    lv_obj_t *arc_img;
    lv_obj_t *glint_clip;               /* 高光裁剪容器 */
    lv_obj_t *glint_img;
    lv_obj_t *glyph[GLYPH_COUNT];       /* 主字形：悦/先/行 */
    lv_obj_t *company[COMPANY_COUNT];   /* 公司名：广/州/安/粤 */
} splash_stage_t;

typedef struct {
    const lv_image_dsc_t *src;
    int32_t x;
    int32_t y;
} glyph_desc_t;

static const glyph_desc_t s_glyph_desc[GLYPH_COUNT] = {
    { &img_brand_yue,  BRAND_YUE_X,  BRAND_YUE_Y  },
    { &img_brand_xian, BRAND_XIAN_X, BRAND_XIAN_Y },
    { &img_brand_xing, BRAND_XING_X, BRAND_XING_Y },
};

static const glyph_desc_t s_company_desc[COMPANY_COUNT] = {
    { &img_brand_comp_guang, BRAND_COMP_GUANG_X, BRAND_COMP_GUANG_Y },
    { &img_brand_comp_zhou,  BRAND_COMP_ZHOU_X,  BRAND_COMP_ZHOU_Y  },
    { &img_brand_comp_an,    BRAND_COMP_AN_X,    BRAND_COMP_AN_Y    },
    { &img_brand_comp_yue,   BRAND_COMP_YUE_X,   BRAND_COMP_YUE_Y   },
};

static splash_stage_t s_boot;
static splash_stage_t s_shutdown;
static bool s_shutdown_active;
static ui_splash_done_cb_t s_done_cb;
static void *s_done_user_data;

/* ------------------------------------------------------------------ */
/* 动画执行回调                                                        */
/* ------------------------------------------------------------------ */

static void anim_exec_x(void *var, int32_t v)
{
    lv_obj_set_x((lv_obj_t *)var, v);
}

static void anim_exec_y(void *var, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)var, v);
}

static void anim_exec_width(void *var, int32_t v)
{
    lv_obj_set_width((lv_obj_t *)var, v);
}

static void anim_exec_image_opa(void *var, int32_t v)
{
    lv_obj_set_style_image_opa((lv_obj_t *)var, (lv_opa_t)v, LV_PART_MAIN);
}

static void anim_exec_bg_opa(void *var, int32_t v)
{
    lv_obj_set_style_bg_opa((lv_obj_t *)var, (lv_opa_t)v, LV_PART_MAIN);
}

/* v = 0 → 品牌深色，v = 255 → 纯黑 */
static void anim_exec_bg_dim(void *var, int32_t v)
{
    lv_color_t c = lv_color_mix(lv_color_black(), lv_color_hex(BRAND_COLOR_BG), (uint8_t)v);
    lv_obj_set_style_bg_color((lv_obj_t *)var, c, LV_PART_MAIN);
}

/* v = 0 → 纯黑，v = 255 → 品牌深色（开机“渐入”） */
static void anim_exec_bg_undim(void *var, int32_t v)
{
    lv_color_t c = lv_color_mix(lv_color_hex(BRAND_COLOR_BG), lv_color_black(), (uint8_t)v);
    lv_obj_set_style_bg_color((lv_obj_t *)var, c, LV_PART_MAIN);
}

/* 纯黑定格阶段占位计时器，避免与 anim_exec_bg_dim 争用同一 exec_cb */
static void anim_exec_noop(void *var, int32_t v)
{
    (void)var;
    (void)v;
}

static void start_anim(lv_obj_t *obj, lv_anim_exec_xcb_t exec,
                       int32_t from, int32_t to,
                       uint32_t duration_ms, uint32_t delay_ms,
                       lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, duration_ms);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_path_cb(&a, path);
    if (done != NULL) {
        lv_anim_set_completed_cb(&a, done);
    }
    lv_anim_start(&a);
}

/* ------------------------------------------------------------------ */
/* 对象构建与销毁                                                      */
/* ------------------------------------------------------------------ */

static lv_obj_t *create_backdrop(lv_obj_t *parent, uint32_t color, lv_opa_t opa)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, SPLASH_SCREEN_SIZE, SPLASH_SCREEN_SIZE);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, true);   /* 拦截触摸，避免穿透到主界面 */
    lv_obj_set_style_bg_color(o, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(o, opa, LV_PART_MAIN);
    return o;
}

static lv_obj_t *create_clip_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(o, 0, LV_PART_MAIN);
    /* 不设置 LV_OBJ_FLAG_OVERFLOW_VISIBLE：默认即按父对象裁剪 */
    return o;
}

static lv_obj_t *create_brand_image(lv_obj_t *parent, const lv_image_dsc_t *src, uint32_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, src);
    /* A8 资源以 recolor 作为实际绘制色，必须显式给出颜色与不透明度 */
    lv_obj_set_style_image_recolor(img, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, LV_PART_MAIN);
    return img;
}

static void build_stage(splash_stage_t *st, lv_obj_t *parent, lv_opa_t backdrop_opa)
{
    st->backdrop = create_backdrop(parent, BRAND_COLOR_BG, backdrop_opa);

    st->arc_clip = create_clip_box(st->backdrop, BRAND_ARC_X, BRAND_ARC_Y,
                                   IMG_BRAND_ARC_W, IMG_BRAND_ARC_H);
    st->arc_img = create_brand_image(st->arc_clip, &img_brand_arc, BRAND_COLOR_ARC);
    lv_obj_set_pos(st->arc_img, 0, 0);

    for (int i = 0; i < GLYPH_COUNT; i++) {
        st->glyph[i] = create_brand_image(st->backdrop, s_glyph_desc[i].src, BRAND_COLOR_TEXT);
        lv_obj_set_pos(st->glyph[i], s_glyph_desc[i].x, s_glyph_desc[i].y);
    }

    for (int i = 0; i < COMPANY_COUNT; i++) {
        st->company[i] = create_brand_image(st->backdrop, s_company_desc[i].src,
                                            BRAND_COLOR_COMPANY);
        lv_obj_set_pos(st->company[i], s_company_desc[i].x, s_company_desc[i].y);
    }

    st->glint_clip = create_clip_box(st->backdrop, GLINT_AREA_X, GLINT_AREA_Y,
                                     GLINT_AREA_W, GLINT_AREA_H);
    st->glint_img = create_brand_image(st->glint_clip, &img_brand_glint, BRAND_COLOR_GLINT);
    lv_obj_set_pos(st->glint_img, -IMG_BRAND_GLINT_W, 0);
}

static void delete_stage(splash_stage_t *st)
{
    /* 先显式清除动画，确保对象释放后不再有动画引用其内存 */
    lv_obj_t *const objs[] = {
        st->arc_clip, st->arc_img,
        st->glint_clip, st->glint_img,
        st->glyph[0], st->glyph[1], st->glyph[2],
        st->company[0], st->company[1], st->company[2], st->company[3],
        st->backdrop,
    };
    for (size_t i = 0; i < sizeof(objs) / sizeof(objs[0]); i++) {
        if (objs[i] != NULL) {
            lv_anim_delete(objs[i], NULL);
        }
    }
    if (st->backdrop != NULL) {
        lv_obj_delete(st->backdrop);   /* 子对象随父对象一并删除 */
    }
    *st = (splash_stage_t){0};
}

/* 延迟删除：在 LVGL 动画完成回调内同步删除 var 会造成 anim_timer 迭代悬空，
   因此这里改为下一轮 LVGL 周期释放对象，子对象随父对象一并删除。 */
static void delete_stage_async(splash_stage_t *st)
{
    if (st->backdrop != NULL) {
        lv_obj_delete_async(st->backdrop);
    }
    *st = (splash_stage_t){0};
}

/* ------------------------------------------------------------------ */
/* 开机动画                                                            */
/* ------------------------------------------------------------------ */

static void boot_fadeout_done_cb(lv_anim_t *a)
{
    (void)a;
    delete_stage_async(&s_boot);
    power_manager_set_timeout_inhibited(false);
    ESP_LOGD(TAG, "开机动画结束");
}

/* 由最后一个公司名字形淡入完成后链式调用，避免与淡入动画争用同一属性 */
static void start_boot_fadeout(void)
{
    for (int i = 0; i < GLYPH_COUNT; i++) {
        start_anim(s_boot.glyph[i], anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
                   BOOT_FADE_MS, BOOT_FADE_CHAIN_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    }
    for (int i = 0; i < COMPANY_COUNT; i++) {
        start_anim(s_boot.company[i], anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
                   BOOT_FADE_MS, BOOT_FADE_CHAIN_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    }
    start_anim(s_boot.arc_img, anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
               BOOT_FADE_MS, BOOT_FADE_CHAIN_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    start_anim(s_boot.glint_img, anim_exec_image_opa, GLINT_SWEEP_OPA, LV_OPA_TRANSP,
               BOOT_FADE_MS, BOOT_FADE_CHAIN_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    start_anim(s_boot.backdrop, anim_exec_bg_opa, LV_OPA_COVER, LV_OPA_TRANSP,
               BOOT_FADE_MS, BOOT_FADE_CHAIN_DELAY_MS, lv_anim_path_ease_in_out,
               boot_fadeout_done_cb);
}

static void boot_glyph_in_done_cb(lv_anim_t *a)
{
    (void)a;
    start_boot_fadeout();
}

void ui_splash_play_boot(void)
{
    if (s_shutdown_active) {
        return;
    }

    delete_stage(&s_boot);
    power_manager_set_timeout_inhibited(true);

    build_stage(&s_boot, lv_screen_active(), LV_OPA_COVER);

    /* 背景由纯黑渐入品牌深色：动画 bg_color 而非 bg_opa，
       既不产生图层，也避免主界面在淡入期间透出 */
    lv_obj_set_style_bg_color(s_boot.backdrop, lv_color_black(), LV_PART_MAIN);
    start_anim(s_boot.backdrop, anim_exec_bg_undim, 0, 255,
               BOOT_BG_IN_MS, 0, lv_anim_path_ease_out, NULL);

    /* 红弧自左向右绘制：裁剪容器宽度由 1 px 展开到整幅弧线 */
    lv_obj_set_width(s_boot.arc_clip, 1);
    start_anim(s_boot.arc_clip, anim_exec_width, 1, IMG_BRAND_ARC_W,
               BOOT_ARC_MS, BOOT_ARC_DELAY_MS, lv_anim_path_ease_out, NULL);

    /* 主字形「悦」「先」「行」依次自下而上浮现 */
    for (int i = 0; i < GLYPH_COUNT; i++) {
        lv_obj_t *g = s_boot.glyph[i];
        uint32_t delay = BOOT_GLYPH_DELAY_MS + (uint32_t)i * BOOT_GLYPH_STEP_MS;

        lv_obj_set_style_image_opa(g, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_y(g, s_glyph_desc[i].y + BOOT_GLYPH_RISE_PX);

        start_anim(g, anim_exec_image_opa, LV_OPA_TRANSP, LV_OPA_COVER,
                   BOOT_GLYPH_MS, delay, lv_anim_path_ease_out, NULL);
        start_anim(g, anim_exec_y, s_glyph_desc[i].y + BOOT_GLYPH_RISE_PX, s_glyph_desc[i].y,
                   BOOT_GLYPH_MS, delay, lv_anim_path_ease_out, NULL);
    }

    /* 公司名「广」「州」「安」「粤」依次自下而上浮现，最后一个字形完成时触发链式淡出 */
    for (int i = 0; i < COMPANY_COUNT; i++) {
        lv_obj_t *c = s_boot.company[i];
        uint32_t delay = BOOT_COMPANY_DELAY_MS + (uint32_t)i * BOOT_COMPANY_STEP_MS;

        lv_obj_set_style_image_opa(c, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_y(c, s_company_desc[i].y + BOOT_COMPANY_RISE_PX);

        start_anim(c, anim_exec_image_opa, LV_OPA_TRANSP, LV_OPA_COVER,
                   BOOT_COMPANY_MS, delay, lv_anim_path_ease_out,
                   (i == COMPANY_COUNT - 1) ? boot_glyph_in_done_cb : NULL);
        start_anim(c, anim_exec_y, s_company_desc[i].y + BOOT_COMPANY_RISE_PX,
                   s_company_desc[i].y, BOOT_COMPANY_MS, delay, lv_anim_path_ease_out, NULL);
    }

    /* 薄荷绿高光掠过：透明度固定，仅平移，避免与后续淡出争用 image_opa */
    lv_obj_set_style_image_opa(s_boot.glint_img, GLINT_SWEEP_OPA, LV_PART_MAIN);
    start_anim(s_boot.glint_img, anim_exec_x, -IMG_BRAND_GLINT_W, GLINT_AREA_W,
               BOOT_GLINT_MS, BOOT_GLINT_DELAY_MS, lv_anim_path_ease_in_out, NULL);
}

/* ------------------------------------------------------------------ */
/* 关机动画                                                            */
/* ------------------------------------------------------------------ */

static void shutdown_fadeout_done_cb(lv_anim_t *a)
{
    (void)a;
    ui_splash_done_cb_t cb = s_done_cb;
    void *ud = s_done_user_data;
    s_done_cb = NULL;
    s_done_user_data = NULL;
    if (cb != NULL) {
        cb(ud);
    }
}

void ui_splash_play_shutdown(ui_splash_done_cb_t done_cb, void *user_data)
{
    if (s_shutdown_active) {
        return;
    }

    delete_stage(&s_boot);
    delete_stage(&s_shutdown);

    s_shutdown_active = true;
    s_done_cb = done_cb;
    s_done_user_data = user_data;

    build_stage(&s_shutdown, lv_screen_active(), LV_OPA_TRANSP);

    /* 舞台快速切入品牌深色 */
    start_anim(s_shutdown.backdrop, anim_exec_bg_opa, LV_OPA_TRANSP, LV_OPA_COVER,
               SHUT_BG_IN_MS, 0, lv_anim_path_ease_out, NULL);

    /* v2 关机阶段不显示高光，保持透明 */
    lv_obj_set_style_image_opa(s_shutdown.glint_img, LV_OPA_TRANSP, LV_PART_MAIN);

    /* 「粤」「安」「州」「广」依次下沉隐去：索引越大越先消失 */
    for (int i = 0; i < COMPANY_COUNT; i++) {
        lv_obj_t *c = s_shutdown.company[i];
        int order = (COMPANY_COUNT - 1) - i;   /* 粤=0, 安=1, 州=2, 广=3 */
        uint32_t delay = SHUT_COMPANY_DELAY_MS + (uint32_t)order * SHUT_COMPANY_STEP_MS;

        start_anim(c, anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
                   SHUT_COMPANY_MS, delay, lv_anim_path_ease_in_out, NULL);
        start_anim(c, anim_exec_y, s_company_desc[i].y,
                   s_company_desc[i].y + SHUT_COMPANY_SINK_PX,
                   SHUT_COMPANY_MS, delay, lv_anim_path_ease_in_out, NULL);
    }

    /* 「行」「先」「悦」依次下沉隐去：索引越大越先消失 */
    for (int i = 0; i < GLYPH_COUNT; i++) {
        lv_obj_t *g = s_shutdown.glyph[i];
        int order = (GLYPH_COUNT - 1) - i;   /* 行=0, 先=1, 悦=2 */
        uint32_t delay = SHUT_GLYPH_DELAY_MS + (uint32_t)order * SHUT_GLYPH_STEP_MS;

        start_anim(g, anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
                   SHUT_GLYPH_MS, delay, lv_anim_path_ease_in_out, NULL);
        start_anim(g, anim_exec_y, s_glyph_desc[i].y, s_glyph_desc[i].y + SHUT_GLYPH_SINK_PX,
                   SHUT_GLYPH_MS, delay, lv_anim_path_ease_in_out, NULL);
    }

    /* 红弧自右向左收缩，末尾 100 ms 淡出消除 1 px 残边 */
    start_anim(s_shutdown.arc_clip, anim_exec_width, IMG_BRAND_ARC_W, 1,
               SHUT_ARC_MS, SHUT_ARC_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    start_anim(s_shutdown.arc_clip, anim_exec_x, BRAND_ARC_X, BRAND_ARC_X + IMG_BRAND_ARC_W - 1,
               SHUT_ARC_MS, SHUT_ARC_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    start_anim(s_shutdown.arc_img, anim_exec_image_opa, LV_OPA_COVER, LV_OPA_TRANSP,
               SHUT_ARC_FADE_MS, SHUT_ARC_FADE_DELAY_MS, lv_anim_path_ease_out, NULL);

    /* 背景渐暗至纯黑（2.50–3.20 s），再定格纯黑至 3.90 s 后通知电源管理执行断电 */
    start_anim(s_shutdown.backdrop, anim_exec_bg_dim, 0, 255,
               SHUT_BG_DIM_MS, SHUT_BG_DIM_DELAY_MS, lv_anim_path_ease_in_out, NULL);
    start_anim(s_shutdown.backdrop, anim_exec_noop, 0, 1,
               SHUT_BLACK_HOLD_MS, SHUT_BG_DIM_DELAY_MS + SHUT_BG_DIM_MS,
               lv_anim_path_linear, shutdown_fadeout_done_cb);
}

/* ------------------------------------------------------------------ */
/* 收尾与回滚                                                          */
/* ------------------------------------------------------------------ */

void ui_splash_shutdown_settle(void)
{
    if (s_shutdown.backdrop == NULL) {
        return;
    }

    /* 释放舞台与品牌对象，但保留纯黑底板，避免断电前主界面闪出 */
    lv_obj_t *backdrop = s_shutdown.backdrop;

    lv_obj_t *const objs[] = {
        s_shutdown.arc_clip, s_shutdown.arc_img,
        s_shutdown.glint_clip, s_shutdown.glint_img,
        s_shutdown.glyph[0], s_shutdown.glyph[1], s_shutdown.glyph[2],
        s_shutdown.company[0], s_shutdown.company[1], s_shutdown.company[2], s_shutdown.company[3],
    };
    for (size_t i = 0; i < sizeof(objs) / sizeof(objs[0]); i++) {
        if (objs[i] != NULL) {
            lv_anim_delete(objs[i], NULL);
            lv_obj_delete(objs[i]);
        }
    }

    s_shutdown = (splash_stage_t){0};
    s_shutdown.backdrop = backdrop;
    s_done_cb = NULL;
    s_done_user_data = NULL;
    ESP_LOGD(TAG, "关机动画收尾完成，保留纯黑底板");
}

void ui_splash_abort(void)
{
    delete_stage(&s_boot);
    delete_stage(&s_shutdown);

    s_shutdown_active = false;
    s_done_cb = NULL;
    s_done_user_data = NULL;
    ESP_LOGW(TAG, "关机动画已回滚清理");
}
