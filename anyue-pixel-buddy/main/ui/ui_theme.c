#include "ui_theme.h"

#include "ui_fonts.h"

void ui_theme_init(void)
{
    ui_fonts_init();
}

const lv_font_t *ui_theme_font_page_title(void) { return ui_font_title_36(); }
const lv_font_t *ui_theme_font_title(void)      { return ui_font_title_36(); }
const lv_font_t *ui_theme_font_label(void)      { return ui_font_label_32(); }
const lv_font_t *ui_theme_font_body(void)       { return ui_font_body_30(); }
const lv_font_t *ui_theme_font_sub(void)        { return ui_font_sub_24(); }
const lv_font_t *ui_theme_font_meta(void)       { return ui_font_cjk_22(); }
const lv_font_t *ui_theme_font_num_lg(void)     { return ui_font_num_96(); }
const lv_font_t *ui_theme_font_num_56(void)     { return ui_font_num_56(); }
const lv_font_t *ui_theme_font_num_md(void)     { return ui_font_title_36(); }
