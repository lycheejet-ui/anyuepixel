#pragma once

/*
 * 统一字体访问层与分级回退链（Stage 7 高分升级版）
 *
 * - 主交互界面采用 24px 正文 / 30px 标题 / 34px 涨跌 / 88px 主数值，均为 4bpp 压缩字库。
 * - 全量 6,763 字 GB2312 18px 字体挂接在回退链末端，保障服务端动态文本零缺字（□）。
 */

#include <stdbool.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化字体回退链（必须在 LVGL 初始化后调用）
 */
void ui_fonts_init(void);

/**
 * @brief 18px 完整 GB2312 兜底正文字体
 */
const lv_font_t *ui_font_body_18(void);

/**
 * @brief 24px 高分中英文正文字体（回退至 18px 全量 GB2312）
 */
const lv_font_t *ui_font_body_24(void);

/**
 * @brief 30px 高分标题字体（回退至 24px 正文 -> 18px 全量 GB2312）
 */
const lv_font_t *ui_font_title_30(void);

/**
 * @brief 兼容接口（映射至 30px 高分标题字体）
 */
const lv_font_t *ui_font_title_22(void);

/**
 * @brief 34px 中等重点数字与涨跌字体
 */
const lv_font_t *ui_font_num_34(void);

/**
 * @brief 88px 大号温度 / 主价格 / 公历日月字体
 */
const lv_font_t *ui_font_num_88(void);

/**
 * @brief 48px 降档数字字体（长价格自动适配时使用）
 */
const lv_font_t *ui_font_clock_48(void);

/**
 * @brief 32px 数字字体（向后兼容保留）
 */
const lv_font_t *ui_font_num_32(void);

/**
 * @brief 预留扩展接口：从 LVGL FS 路径挂载二进制生僻字库
 */
esp_err_t ui_fonts_mount_ext_binfont(const char *lv_fs_path);

/**
 * @brief 卸载扩展二进制字体，恢复默认回退链
 */
void ui_fonts_unmount_ext_binfont(void);

/**
 * @brief 是否已挂载外部 SPIFFS 二进制扩展字体
 */
bool ui_fonts_has_ext_binfont(void);

#ifdef __cplusplus
}
#endif
