#include "ui_fonts.h"

#include <string.h>
#include "esp_log.h"

static const char *TAG = "ui_fonts";

LV_FONT_DECLARE(font_anyue_cjk_22);
LV_FONT_DECLARE(font_anyue_sub_24);
LV_FONT_DECLARE(font_anyue_body_30);
LV_FONT_DECLARE(font_anyue_label_32);
LV_FONT_DECLARE(font_anyue_title_36);
LV_FONT_DECLARE(font_anyue_num_56);
LV_FONT_DECLARE(font_anyue_num_96);

static lv_font_t s_cjk_22;
static lv_font_t s_sub_24;
static lv_font_t s_body_30;
static lv_font_t s_label_32;
static lv_font_t s_title_36;
static lv_font_t s_num_56;
static lv_font_t s_num_96;
static lv_font_t *s_ext_binfont = NULL;
static bool s_inited = false;

void ui_fonts_init(void)
{
    if (s_inited) {
        return;
    }

    s_cjk_22 = font_anyue_cjk_22;
    s_cjk_22.fallback = &lv_font_montserrat_22;

    s_sub_24 = font_anyue_sub_24;
    s_sub_24.fallback = &s_cjk_22;

    s_body_30 = font_anyue_body_30;
    s_body_30.fallback = &s_sub_24;

    s_label_32 = font_anyue_label_32;
    s_label_32.fallback = &s_body_30;

    s_title_36 = font_anyue_title_36;
    s_title_36.fallback = &s_label_32;

    s_num_56 = font_anyue_num_56;
    s_num_56.fallback = &s_label_32;

    s_num_96 = font_anyue_num_96;
    s_num_96.fallback = &s_num_56;

    s_inited = true;
    ESP_LOGI(TAG, "2.16寸双字重字体就绪: 22/24/30 Medium + 32/36/56/96 SemiBold");
}

const lv_font_t *ui_font_cjk_22(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_cjk_22;
}

const lv_font_t *ui_font_sub_24(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_sub_24;
}

const lv_font_t *ui_font_body_30(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_body_30;
}

const lv_font_t *ui_font_label_32(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_label_32;
}

const lv_font_t *ui_font_title_36(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_title_36;
}

const lv_font_t *ui_font_num_56(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_num_56;
}

const lv_font_t *ui_font_num_96(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_num_96;
}

const lv_font_t *ui_font_body_18(void) { return ui_font_cjk_22(); }
const lv_font_t *ui_font_body_24(void) { return ui_font_sub_24(); }
const lv_font_t *ui_font_title_30(void) { return ui_font_body_30(); }
const lv_font_t *ui_font_title_22(void) { return ui_font_label_32(); }
const lv_font_t *ui_font_num_34(void) { return ui_font_title_36(); }
const lv_font_t *ui_font_num_88(void) { return ui_font_num_96(); }
const lv_font_t *ui_font_clock_48(void) { return ui_font_num_56(); }
const lv_font_t *ui_font_num_32(void) { return ui_font_label_32(); }

esp_err_t ui_fonts_mount_ext_binfont(const char *lv_fs_path)
{
    if (lv_fs_path == NULL || lv_fs_path[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_inited) {
        ui_fonts_init();
    }

    lv_font_t *loaded = lv_binfont_create(lv_fs_path);
    if (loaded == NULL) {
        ESP_LOGW(TAG, "加载扩展二进制字体失败: %s", lv_fs_path);
        return ESP_ERR_NOT_FOUND;
    }

    loaded->fallback = &lv_font_montserrat_22;
    lv_font_t *old = s_ext_binfont;
    s_cjk_22.fallback = loaded;
    s_ext_binfont = loaded;

    if (old != NULL) {
        lv_binfont_destroy(old);
    }

    ESP_LOGI(TAG, "已挂载扩展二进制字体: %s", lv_fs_path);
    return ESP_OK;
}

void ui_fonts_unmount_ext_binfont(void)
{
    if (!s_inited) {
        return;
    }
    s_cjk_22.fallback = &lv_font_montserrat_22;
    if (s_ext_binfont != NULL) {
        lv_binfont_destroy(s_ext_binfont);
        s_ext_binfont = NULL;
        ESP_LOGI(TAG, "已卸载扩展二进制字体");
    }
}

bool ui_fonts_has_ext_binfont(void)
{
    return s_ext_binfont != NULL;
}
