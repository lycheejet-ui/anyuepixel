#pragma once

/*
 * 统一字体访问层与分级回退链（2.16 英寸 AMOLED 大字阶双字重版）
 *
 * - Medium (500)：22px 全量 GB2312 兜底 / 24px 辅助描述 / 30px 正文与控件标签
 * - SemiBold (600)：32px 设置大条目与主按键 / 36px 页面主标题 / 56px 次大数值 / 96px 主焦点数值
 * - 全量 4bpp RLE 压缩存储于 Flash .rodata（LV_FONT_FMT_TXT_LARGE=1 支持 >1MB 22px 全字库索引）
 */

#include <stdbool.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_fonts_init(void);

const lv_font_t *ui_font_cjk_22(void);
const lv_font_t *ui_font_sub_24(void);
const lv_font_t *ui_font_body_30(void);
const lv_font_t *ui_font_label_32(void);
const lv_font_t *ui_font_title_36(void);
const lv_font_t *ui_font_num_56(void);
const lv_font_t *ui_font_num_96(void);

/* 兼容别名 */
const lv_font_t *ui_font_body_18(void);
const lv_font_t *ui_font_body_24(void);
const lv_font_t *ui_font_title_30(void);
const lv_font_t *ui_font_title_22(void);
const lv_font_t *ui_font_num_34(void);
const lv_font_t *ui_font_num_88(void);
const lv_font_t *ui_font_clock_48(void);
const lv_font_t *ui_font_num_32(void);

esp_err_t ui_fonts_mount_ext_binfont(const char *lv_fs_path);
void ui_fonts_unmount_ext_binfont(void);
bool ui_fonts_has_ext_binfont(void);

#ifdef __cplusplus
}
#endif
