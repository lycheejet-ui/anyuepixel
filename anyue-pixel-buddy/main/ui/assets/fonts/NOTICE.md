# 中文字体资产声明与许可说明

## 字体来源与许可证

- **字体族**：Noto Sans SC (`NotoSansSC-Regular.otf`)
- **版权声明**：Copyright 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source' / Noto Project
- **许可证**：**SIL Open Font License, Version 1.1**（完整原文见同目录 [`OFL.txt`](OFL.txt)）
- **生成工具**：[`lv_font_conv`](https://github.com/lvgl/lv_font_conv)（LVGL 9 压缩位图字体格式）

## 本目录生成文件

| 文件 | 尺寸 / 格式 | 字符覆盖范围 | 用途 |
|---|---|---|---|
| `font_anyue_cjk_18.c` | 18 px, 4 bpp, RLE 压缩 | 完整 GB2312 一/二级汉字 + 中英文标点 + ASCII + 项目静态 UI 字符串 | 全局中文正文、日期星期、城市列表、状态与助手回复 |
| `font_anyue_title_22.c` | 22 px, 4 bpp, RLE 压缩 | 产品静态 UI 标题子集 + `·℃°` + 可打印 ASCII | 品牌「悦先行」、天气描述、页面标题 |

## 扩展与回退策略

- 代码通过 [`ui_fonts.h`](../../ui_fonts.h) 串联 LVGL fallback 链：`title_22 -> body_18 -> [可选 SPIFFS binfont] -> montserrat_18 -> LVGL placeholder`。
- 禁止手工修改生成的 `.c` 字体文件；如需增补静态字符或调整字号，请修改 [`tools/gen_cjk_fonts.py`](../../../../tools/gen_cjk_fonts.py) 并重新生成。
