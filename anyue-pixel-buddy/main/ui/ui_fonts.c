#include "ui_fonts.h"

#include <string.h>
#include "esp_log.h"

static const char *TAG = "ui_fonts";

LV_FONT_DECLARE(font_anyue_cjk_18);
LV_FONT_DECLARE(font_anyue_title_22);

static lv_font_t s_body_18;
static lv_font_t s_title_22;
static lv_font_t *s_ext_binfont = NULL;
static bool s_inited = false;

void ui_fonts_init(void)
{
    if (s_inited) {
        return;
    }

    s_body_18 = font_anyue_cjk_18;
    s_body_18.fallback = &lv_font_montserrat_18;

    s_title_22 = font_anyue_title_22;
    s_title_22.fallback = &s_body_18;

    s_inited = true;
    ESP_LOGI(TAG, "字体系统就绪: 18px CJK(GB2312) + 22px 标题 + 32/48px 数字回退链");
}

const lv_font_t *ui_font_body_18(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_body_18;
}

const lv_font_t *ui_font_title_22(void)
{
    if (!s_inited) {
        ui_fonts_init();
    }
    return &s_title_22;
}

const lv_font_t *ui_font_clock_48(void)
{
    return &lv_font_montserrat_48;
}

const lv_font_t *ui_font_num_32(void)
{
    return &lv_font_montserrat_32;
}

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

    loaded->fallback = &lv_font_montserrat_18;
    lv_font_t *old = s_ext_binfont;
    s_body_18.fallback = loaded;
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
    s_body_18.fallback = &lv_font_montserrat_18;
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
