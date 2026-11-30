#pragma once

/*
 * 统一字体访问层与扩展接口
 *
 * - 构建期生成 Noto Sans SC 18px（完整 GB2312 + 标点 + ASCII）与 22px 标题子集，
 *   直接编入 Flash .rodata，零运行期堆风险。
 * - 默认回退链：title_22 -> body_18 -> [可选 SPIFFS binfont] -> montserrat_18 -> placeholder。
 * - 后续若需支持生僻字，可通过 ui_fonts_mount_ext_binfont() 从 SPIFFS storage 分区加载
 *   LVGL 原生二进制字体（lv_binfont_create），无需引入 FreeType。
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
 * @brief 18px 中英文正文字体（Noto Sans SC GB2312 + Montserrat 18 回退）
 */
const lv_font_t *ui_font_body_18(void);

/**
 * @brief 22px 产品静态中文标题字体（Noto Sans SC 标题子集 -> body_18 回退）
 */
const lv_font_t *ui_font_title_22(void);

/**
 * @brief 48px 大号时间/主数字字体（Montserrat 48 Latin）
 */
const lv_font_t *ui_font_clock_48(void);

/**
 * @brief 32px 温度/辅助数字字体（Montserrat 32 Latin）
 */
const lv_font_t *ui_font_num_32(void);

/**
 * @brief 预留扩展接口：从 LVGL FS 路径（如 SPIFFS storage 分区）挂载二进制生僻字库
 *
 * @param lv_fs_path LVGL 文件系统路径，例如 "S:/fonts/ext_cjk_18.bin"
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
