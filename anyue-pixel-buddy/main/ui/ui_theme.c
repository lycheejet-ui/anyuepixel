#include "ui_theme.h"

#include "ui_fonts.h"

void ui_theme_init(void)
{
    ui_fonts_init();
}

const lv_font_t *ui_theme_font_title(void)
{
    return ui_font_title_30();
}

const lv_font_t *ui_theme_font_body(void)
{
    return ui_font_body_24();
}

const lv_font_t *ui_theme_font_num_lg(void)
{
    return ui_font_num_88();
}

const lv_font_t *ui_theme_font_num_md(void)
{
    return ui_font_num_34();
}
