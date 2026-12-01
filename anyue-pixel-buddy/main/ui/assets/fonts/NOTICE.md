# 中文字库资源说明（ANYUE Pixel Buddy 2.16 英寸 AMOLED 大字阶双字重版）

本目录存放由 `tools/gen_cjk_fonts.py` 通过 `lv_font_conv`（4 bpp、RLE 压缩）构建期生成的 LVGL 9 字体：

- **字体源**：`Noto Sans SC` 静态字重 `Medium (500)` 与 `SemiBold (600)`（SIL Open Font License 1.1），彻底改善 2.16 寸屏阅读距离下的笔画清晰度与对比度。
- **单线程解码安全护栏**：`sdkconfig.defaults` 锁定 `CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=1`（防止 LVGL 9.6.0 `font_fmt_rle` 多线程并发踩踏）与 `CONFIG_LV_FONT_FMT_TXT_LARGE=y`（支持 22px 全量 GB2312 字库 `>1 MB` 索引）。
- **分级字体体系**：
  - `font_anyue_cjk_22.c` — 22 px Medium（全量 GB2312 一/二级 6,763 汉字 + 常用标点 + ASCII）
  - `font_anyue_sub_24.c` — 24 px Medium（辅助描述、状态词、信号/时间副标）
  - `font_anyue_body_30.c` — 30 px Medium（主要中文正文、语音回答、Wi-Fi SSID 与键盘按键）
  - `font_anyue_label_32.c` — 32 px SemiBold（设置主行标题、重要选项、大触控按钮）
  - `font_anyue_title_36.c` — 36 px SemiBold（页面主标题、城市、星期、证券名与涨跌幅）
  - `font_anyue_num_56.c` — 56 px SemiBold（亮度/音量读数、电池电压、长价格自动降档）
  - `font_anyue_num_96.c` — 96 px SemiBold（实时温度、公历日月、主股价、电量 SOC 主焦点数字）

如需重新生成字库，请在项目根目录执行：

```bash
python3 tools/gen_cjk_fonts.py
```
