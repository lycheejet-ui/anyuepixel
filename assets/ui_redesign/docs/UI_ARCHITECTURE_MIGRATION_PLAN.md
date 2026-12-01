# ANYUE Pixel Buddy — 现有 UI 架构审计与固件迁移方案

> 本文档面向确认视觉方案后的后续 ESP32-S3 固件实施阶段。当前阶段仅输出差距分析与技术改造方案，**不直接修改任何固件源码或已有素材**。

---

## 1. 现有工程 UI 架构审计（已核查文件）

已核查 `anyue-pixel-buddy/main/ui/` 与 `anyue-pixel-buddy/tools/` 现有实现：

1. **视口分割与导航骨架**（[`ui_hw_baseline.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_hw_baseline.c#L257-L304) 与 [`ui_shell.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_shell.c#L24-L150)）：
   - `ui_hw_baseline_create()` 在屏幕顶部固定放置 `480×48` 顶栏（`#111F3D`），包含 `16 px` Montserrat 英文标题（`"ANYUE PIXEL BUDDY"`）、Wi-Fi 图标、时间/电量文本及 `46×36 px` 红色设置按钮（小于 `48×48 px` 最小触控标准）。
   - `ui_shell_init()` 在屏幕底部固定放置 `480×52` 四按钮 Tab 栏（`SHELL_DOCK_TOP = 428`, `SHELL_DOCK_H = 52`, `SHELL_TAB_W = 120`），按钮标签为 `"小悦" / "天气" / "行情" / "语音"`（`ui_font_body_18()`）。
   - 四个主模块实际可用视口被压缩为中部的 `480×380`（`y = 48..428`，`SHELL_VIEW_TOP = 48`, `SHELL_VIEW_H = 380`），且通过 `lv_obj_set_hidden()` 硬切换，`行情` 与 `语音` 目前仅为 `create_placeholder_view()` 卡片占位。
2. **宠物视图与手势冲突风险**（[`ui_pet.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_pet.c#L37-L120)）：
   - 当前硬编码 `PET_VIEW_TOP = 48`、`PET_VIEW_H = 380`。
   - 从 Flash 嵌入的 `xiaoyue_sheet.bin`（`504 KB`，`48×48` ARGB8888 单元格）在换帧时以 `PET_SCALE = 7` 最近邻展开到一片可复用 PSRAM `RGB565` 缓冲（`336×336×2 ≈ 225.8 KB`，按 `#0B162C` 预乘），避免 LVGL 软件逐行缩放大图导致的内存抖动与低帧率。
   - 视图内自带本地滑动阈值 `PET_SWIPE_MIN_PX = 36` 与轻触/摇晃（IMU 10 Hz）判断，未来接入全屏横向切页与上滑设置时必须与全局手势仲裁统一。
3. **时钟与天气视图**（[`ui_clock_weather.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_clock_weather.c#L29-L90)）：
   - 同样受限于 `CW_VIEW_TOP = 48`、`CW_VIEW_H = 380`，使用 `#111F3D` 多卡片布局，同时嵌入一份 `96×96` 小悦头像（`CW_AVATAR_SCALE = 2`），时间使用 `ui_font_clock_48()`（`48 px`），状态/城市/天气辅助文字使用 `18 px` 正文字体。
4. **设置覆盖层**（[`ui_settings.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_settings.c#L15-L100)）：
   - 由顶栏齿轮点击触发 `ui_settings_open()` 显隐切换；目前为全英文标签（`"AMOLED Brightness"`, `"Speaker Volume"` 等，多处 `16 px` 字体）加传统卡片列表，无上滑手势呼出与下拉关闭。
5. **字体系统与 Flash/SPIFFS 分区**（[`ui_fonts.h`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_fonts.h#L1-L65)、[`ui_fonts.c`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/ui/ui_fonts.c#L1-L85)、[`gen_cjk_fonts.py`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/tools/gen_cjk_fonts.py#L1-L62)、[`partitions.csv`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/partitions.csv)）：
   - 当前为 `font_anyue_cjk_18.c`（源码 `5.8 MB`，完整 GB2312 + ASCII）+ `font_anyue_title_22.c`（源码 `122 KB`，静态标题子集）+ LVGL 内置 `montserrat_18/32/48` + 预留 `lv_binfont_create()` SPIFFS 扩展接口。
   - 分区表配置了 **`8 MB` `factory` 应用分区** 与 **`7 MB` `storage` SPIFFS 分区**，空间充裕。

---

## 2. 新旧 UI 架构差异对照表

| 维度 | 现行固件实现 | 重构目标方案 |
|---|---|---|
| **主页面视口** | 顶栏 `48 px` + 底栏 `52 px` 挤压出 `480×380` | **完整 `480×480` 全屏**，移除顶栏与底栏 |
| **主模块切换** | 底部 4 个 `120×51 px` 固定 Tab 按钮 + `lv_obj_set_hidden` | **横向线性分页轮播**（`|Δx| >= 50 px`，`180–240 ms`），底部仅保留 4 点被动指示条 |
| **系统设置入口** | 顶栏 `46×36 px` 小红色齿轮图标，全英文卡片模态 | **任意主页面上滑（`Δy <= -60 px`）进入独立全屏设置层**；中文大标签 + 大砖块 + `56×56 px` 返回兜底 |
| **字体最小下限** | 含大量 `12/16 px` Montserrat 与 `18 px` CJK | **严禁 `< 20 px` 文本**；时间/价格 `56–64 px`，温度/涨跌 `36–52 px`，标题 `30–34 px`，正文 `24–28 px`，次要下限 `20–22 px` |
| **吉祥物与资产** | `xiaoyue_sheet.bin`（`48×48` 像素机器人 7× 放大） | **笑虾虾广式虾饺 IP**（6 种情绪各 3–4 帧高清动画）；原 `xiaoyue_pack/` 与已有素材完整保留不覆盖 |
| **Market & Voice** | 仅占位卡片 `"即将上线"` | 完整实现 **股票行情**（默认 `SSE:000001`、A 股红涨绿跌、6 位数字键盘）与 **语音助手**（PTT 按住说话 4 态、1–2 行摘要） |

---

## 3. LVGL 9.6.0 实施架构建议

### 3.1 页面轮播与全球手势仲裁器（`ui_shell.c` 重构）

- **不建议直接裸用 `lv_tileview` 默认滚动**：原因在于语音助手的「按住说话」、行情 6 位数字键盘弹窗、设置页亮度/音量滑条拖动都需要**抢占式锁定横向/纵向滑屏**，而 `lv_tileview` 内部手势状态机难以在按住不滑动的临界期干净阻止父容器偷走事件。
- **推荐方案：自研轻量 `4×480` 横向容器 + `lv_anim_t` 缓动**：
  1. 在全屏根容器 `s_root`（`480×480`）下建立横向舞台 `s_carousel`（`1920×480`），四个模块容器 `pages[0..3]`（`480×480`）依次排布于 `x = 0, 480, 960, 1440`。
  2. 提供统一锁接口 `void ui_shell_set_gesture_lock(bool locked)`：
     - `ui_voice` 在 PTT 按钮 `LV_EVENT_PRESSED` 时加锁、`RELEASED/PRESS_LOST` 时解锁。
     - `ui_market` 在打开 6 位数字输入遮罩时加锁、关闭时解锁。
     - `ui_settings` 在滑条 `PRESSING` 期间锁住纵向下滑退出，并在列表滚动 `lv_obj_get_scroll_top(body) > 0` 时禁止下滑退出触发。
  3. 根层在 `LV_EVENT_PRESSING / RELEASED` 追踪 `(dx, dy)`：
     - 未锁定时：超过 `15 px` 死区后按 `1.5×` 比例锁定单轴方向。
     - 横向满足 `|dx| >= 50`：线性翻一页（`clamp(idx ± 1, 0, 3)`），以 `200 ms` `lv_anim_path_ease_out` 更新 `s_carousel` `x` 坐标与底部 4 点指示条；非当前页停止非必要动画帧定时器以省电。
     - 纵向上滑满足 `dy <= -60`：呼出 `ui_settings_open()`，**保持 `s_active_idx` 与各页业务状态不变，不销毁也不重初始化主模块**。
     - 未过阈值（总位移 `< 15 px`）：正常透传给当前页点击逻辑（如 `ui_pet` 轻触触发笑虾虾互动气泡）。

### 3.2 独立 Settings 层设计（`ui_settings.c` 重构）

- 作为 `480×480` 独立容器挂载于 `s_carousel` 之上（同级叠加），关闭状态位于 `y = 480` 并隐藏；打开时用 `200 ms` `lv_anim_t` 从 `y = 480 → 0` 上滑进入。
- 全部采用大触控热区：顶部 `56×56 px` 返回按钮、`68 px` 高亮度/音量大滑条、`2×2`（`~214×102 px`）功能砖覆盖 **Wi-Fi / 息屏 / 电量 / 关于（硬件诊断入口）**，文字精简且全部 `>= 20 px`。
- 直接复用现有 `power_manager_*`（NVS 节流写入策略）、`wifi_manager_*`、`board_rtc` 等底层接口。

### 3.3 字体分层与 Flash / SPIFFS 存储预算

利用当前 **`8 MB` `factory` + `7 MB` `storage`（SPIFFS）** 充裕分区空间，建议升级 [`tools/gen_cjk_fonts.py`](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/tools/gen_cjk_fonts.py) 产出如下分级字库：

| 字体资源 | 字号 | 字符范围 | 载体与预估 Flash/SPIFFS | 用途 |
|---|---|---|---|---|
| `font_anyue_num_96` / `72` / `64` / `48` / `36` | `96 / 72 / 64 / 48 / 36 px` | `0-9 : . + - % ° ℃ ▲ ▼ 月 日` 等核心数字与日期字符 | Flash `.rodata`（约 `55–90 KB`） | 天气大温度（`96 px`）、日历公历（`70 px`）、行情主价格（`62 px`） |
| `font_anyue_title_32` | `32 px` | 静态 UI 标题、城市、指数、设置词集 | Flash `.rodata`（约 `45–80 KB`） | 模块标题、指数名称、`系统设置` |
| `font_anyue_cjk_26` | `26 px` | 高频常用汉字 ~3,500 字（GB2312 一级字）+ 标点 ASCII | Flash `.rodata`（4bpp 压缩约 `1.0–1.3 MB`）或全 GB2312（约 `1.7–1.9 MB`） | 气泡、天气状态、语音摘要、按钮标签 |
| `font_anyue_helper_22` / `20` | `22 / 20 px` | 静态状态词与数字单位子集 | Flash `.rodata`（约 `40–70 KB`） | `SSE:000001`、`实时`、`离线缓存` |
| 可选 `S:/fonts/ext_cjk_26.bin` | `26 px` | 生僻字补充（通过现有 `ui_fonts_mount_ext_binfont` 挂载） | `storage` SPIFFS（`7 MB` 分区余量充足） | 语音长回答摘要生僻字兜底 |

### 3.4 「笑虾虾」高分辨率动画管线与 DMA 内存保护

- **必须保留的显示硬约束**：继续维持 `board_display.c` 当前经过真机验证的 **20 行内部 DMA 单缓冲（19.2 KB）** 与黑屏零亮度冷启动时序，绝不恢复 PSRAM 双缓冲大帧策略（防 `spicommon_dma_setup_priv_buffer` OOM）。
- **推荐渲染策略（延续 `ui_pet.c` 高效思路，拒绝 LVGL 运行时软件缩放）**：
  - 保留原 `xiaoyue_sheet.bin` / `xiaoyue_pack/` 不覆盖；新增独立转换工具（如 `tools/gen_xiaoxiaxia_assets.py`）将 `assets/mascot/xiaoxiaxia/animation/*/*.png` 在构建期预缩放到目标展示尺寸 **`340×340`**（按背景 `#0B1620` 预乘转 `RGB565` 或 QOI/RLE 压缩帧）写入 **SPIFFS `storage` 分区**（20 帧原始 `340×340` RGB565 共约 `4.4 MB`，压缩后约 `1.5–2.2 MB`，轻松放入 `7 MB` SPIFFS）。
  - 运行期在 PSRAM 分配 **1 块** `340×340×2 = 231.2 KB` 帧缓冲，切换动作帧时从 SPIFFS 直接解码写入该缓冲区并触发 `lv_obj_invalidate()`，既保证视网膜级 1:1 清晰度，又将 CPU 与 DMA 占用降至最低。

---

## 4. 逐文件改造路线图与安全边界清单

### 4.1 后续固件实施文件清单

1. **新增工具与字体生成**：更新 `tools/gen_cjk_fonts.py`，新增 `tools/gen_xiaoxiaxia_assets.py`（输入为 `assets/mascot/xiaoxiaxia/`，绝不覆盖 `xiaoyue_pack/`）。
2. **字体访问层**：更新 `main/ui/ui_fonts.{h,c}` 暴露 `ui_font_num_64/48/36`、`ui_font_title_32`、`ui_font_body_26`、`ui_font_helper_22/20`。
3. **全局外壳与手势仲裁**：重构 `main/ui/ui_shell.{h,c}`（4 页 `480×480` 线性横向轮播 + 4 点指示器 + 全局手势锁 + 上滑呼出 Settings）并精简移除 `ui_hw_baseline.c` 中的 `48 px` 固定顶栏（保留硬件诊断视图供设置「关于」跳转）。
4. **模块一（笑虾虾）**：重构 `main/ui/ui_pet.{h,c}` 接入笑虾虾 6 种情绪帧资产、全屏居中布局、`Lv` 轻胶囊与轻触气泡。
5. **模块二（天气与日历）**：重构 `main/ui/ui_clock_weather.{h,c}` 为全屏 `480×480` 双模式容器（具体规范见 [WEATHER_CALENDAR_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/WEATHER_CALENDAR_SPEC.md)）：
   - 默认展示 **Weather**（方形大圆角组件、7 天气动态渐变背景、`96 px` 当前温度、左对齐城市/矢量天气/高低温、`缓存` 简洁胶囊）；扩展 `api_contract.h` `api_weather_t` 增加向后兼容的 `temp_max_c / temp_min_c`。
   - 单击屏幕（`160–220 ms` 淡入淡出）切换至 **Calendar**（深墨青底 + 公历 + 星期 + 1900–2100 HKO 离线确定性农历引擎 + `/v1/calendar` 或 SPIFFS 权威黄历宜忌 + `Asia/Shanghai` 零点自动刷新），保留当前会话状态、重启回 Weather。
6. **模块三（股票行情）**：新增 `main/ui/ui_market.{h,c}`（规范见 [MARKET_UI_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/MARKET_UI_SPEC.md)），采用极简三行无卡片布局（名称+代码+状态 / `88–96 px` 自适应等宽价格 / `34 px` 涨跌），对接 `api_contract.h` `api_quote_t` 与 `api_instrument_t`，按 `instrument` 前缀自动切换 A/港红涨绿跌与美股绿涨红跌，点击首行唤起代码输入键盘并加锁横向滑屏。
7. **模块四（笑虾虾 · 语音）**：新增 `main/ui/ui_voice.{h,c}`（规范见 [VOICE_ASSISTANT_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/VOICE_ASSISTANT_SPEC.md)），复用 `ui_pet` 的笑虾虾表情资产（正面待机 / 侧耳聆听 / curious 思考 / 说话张口 / happy 完成），实现全屏 Voice-First 状态机、零转录字幕、Push-to-Talk 锁切页、播报中按住立即打断（Barge-in）及 `/v1/assistant/turn` 结构化短摘要展示。
8. **独立设置层**：重构 `main/ui/ui_settings.{h,c}` 为上滑覆盖层、全中文短标签与大尺寸滑条/功能砖，接入 `ui_wifi.c` 与诊断页跳转。

### 4.2 严格保持不变的既有基础设施约束

- 工具链版本不变：**ESP-IDF 6.0.2 · LVGL 9.6.0 · Waveshare BSP 2.0.1**。
- 禁止修改只读的 **Waveshare Vendor Repository**。
- 禁止改动以下底层模块：`board_display.{h,c}`（已验证的冷启黑屏与 20 行 DMA 单缓冲）、`power_manager.{h,c}` / `AXP2101`、网络底层与 `wifi_manager`、RTC 驱动、音频底层驱动、已有 `logo_anim_pack/` / `yuexianxing_anyue_pack_v2/` / `xiaoyue_pack/`。
- 所有重构工作待当前设计稿与本迁移方案经您审阅确认后再行启动。
