# ANYUE Pixel Buddy 字库清单与授权声明

本目录存放由 `tools/gen_cjk_fonts.py` 通过 `lv_font_conv` 构建期生成的 LVGL 9 压缩点阵字体文件（4 bpp、RLE 压缩，编入 Flash `.rodata`，运行期零内部 SRAM 占用）：

| 文件 | 规格 | 覆盖范围 | 典型用途 |
|---|---|---|---|
| `font_anyue_cjk_18.c` | 18 px, 4 bpp, RLE 压缩 | 完整 GB2312-80 一/二级汉字（6,763 字）+ GB2312 标点 + ASCII + 扫描 UI | 全链路末端兜底，确保动态下发的股票/语音/黄历字符零 `□` 缺字 |
| `font_anyue_body_24.c` | 24 px, 4 bpp, RLE 压缩 | 扫描静态 UI + 粤语短句/农历/黄历/城市/行情/设置高频集合 + ASCII | 主模块正文、气泡、摘要、日历宜忌与系统设置卡片正文 |
| `font_anyue_title_30.c` | 30 px, 4 bpp, RLE 压缩 | 同 24 px 全量高频静态集合 + ASCII | 页面标题、股票/城市名称、星期、农历主标签、按住说话/状态标题 |
| `font_anyue_num_34.c` | 34 px, 4 bpp, RLE 压缩 | `0-9 . + - ( ) % : ° /` 与空格 | 股票涨跌额与涨跌幅重点数值 |
| `font_anyue_num_88.c` | 88 px, 4 bpp, RLE 压缩 | `0-9 . + - : °` 与空格 | 天气当前温度、日历公历大数字、股票主价格 |

- **字体来源**：Google Noto Sans SC (`NotoSansSC-Regular.otf`)
- **开源许可**：[SIL Open Font License 1.1](OFL.txt)
- 请勿手工编辑生成的 `.c` 字体文件；若新增静态 UI 汉字，请运行 `python3 tools/gen_cjk_fonts.py` 重新生成并核查 100% 覆盖报告。
