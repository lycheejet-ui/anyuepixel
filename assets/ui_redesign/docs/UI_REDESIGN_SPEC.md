# ANYUE Pixel Buddy — 四模块全屏触控 UI 设计规范（Parts B–G）

> 硬件平台：Waveshare ESP32-S3-Touch-AMOLED-2.16 · 480×480 像素 CO5300 AMOLED · LVGL 9.6.0  
> 设计目标：**大图形、大字体、少文字、强识别、直接操作**——打造广州本土桌面智能伴侣，而非手机 UI 缩小版。

---

## 1. 视觉规范与色彩系统

- **画布尺寸**：原生 `480×480` 像素（1:1 点对点渲染）。
- **全局暗色风格**：
  - 主背景：`#0B1620`（AMOLED 纯净深墨底）
  - 交互轻面：`rgba(255, 255, 255, 0.08)`，细腻描边 `rgba(255, 255, 255, 0.12)`，仅用于可点击按钮、数字键盘、设置滑条与设置功能砖；**禁止**堆砌传统手机卡片、重阴影和多余分隔线。
  - 主文本：`#F8FAFC`；次级文本：`#94A3B8` / `#CBD5E1`
  - 品牌点缀红（悦先行 / 笑虾虾）：`#ED0006` / `#E54042`
  - 中国 A 股涨跌色：**红涨** `#FF4D57`（`▲`），**绿跌** `#2EE59D`（`▼`）
  - 状态色：实时 `#2EE59D`、延迟/离线缓存 `#F59E0B`、播报/提示青绿 `#7CFFD6`
- **已完成吉祥物资产引用（Part A）**：
  - 主界面「笑虾虾」直接复用已验收的 Part A 资产目录 [`assets/mascot/xiaoxiaxia/`](file:///Users/JethroLai/agy-test/anyuepixel/assets/mascot/xiaoxiaxia/README.md)（包含 6 种情绪静态主图与 2–4 帧循环动画 / Sprite Sheet），保留高分辨率 PNG/SVG 母版。

---

## 2. 信息架构与导航禁止清单

### 2.1 四个全屏主模块（固定线性顺序，不循环跳转）

1. **`01` 笑虾虾（Mascot，开机默认首屏）**
2. **`02` 天气与日历（Weather & Calendar，单击切换双模式，详见 [WEATHER_CALENDAR_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/WEATHER_CALENDAR_SPEC.md)）**
3. **`03` 股票行情（Market，极简三行，详见 [MARKET_UI_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/MARKET_UI_SPEC.md)）**
4. **`04` 笑虾虾语音助手（Voice-First, Mascot-Driven，详见 [VOICE_ASSISTANT_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/VOICE_ASSISTANT_SPEC.md)）**

每个主模块独占完整的 `480×480` 画面。底部仅保留一个极简的 4 点被动页码指示条（当前页为 `#ED0006` 胶囊点）和底边 `42×4 px` 上滑提示微条。

### 2.2 明确禁止项

- 禁止底部 Tab Bar（移除原 `52 px` 底部导航栏）
- 禁止顶部常驻状态栏（移除原 `48 px` 顶栏与小齿轮按钮）
- 禁止四个模块的常驻切换按钮或图标入口
- 禁止传统手机式多卡片 Dashboard 堆叠与长文本段落

---

## 3. 手势状态机与仲裁优先级

详见交互流程图：[interaction_flow.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/diagrams/interaction_flow.png) · [interaction_flow.svg](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/diagrams/interaction_flow.svg)。

### 3.1 手势阈值与动效参数

| 动作 | 触发阈值与方向锁 | 边界行为 | 过渡动画 |
|---|---|---|---|
| **左/右滑切换主模块** | `|Δx| >= 50 px` 且 `|Δx| >= 1.5 × |Δy|` | 线性分页 `0 ↔ 1 ↔ 2 ↔ 3`，单手势仅切 1 页，首尾停驻不循环 | `180–240 ms` Ease-Out 横向滑动 |
| **上滑呼出系统设置** | `Δy <= -60 px` 且 `|Δy| >= 1.5 × |Δx|` | 从任意主模块进入独立 Settings 层；**保留原模块索引与运行状态，不重建页面** | `180–240 ms` 纵向平滑上移覆盖 |
| **下滑退出系统设置** | 仅当 Settings `scroll_top == 0` 且 `Δy >= 60 px` | 返回进入前的原主模块；顶部左上角另设 `56×56 px` 返回按钮作兜底 | `180–240 ms` 纵向下移退出 |
| **页面内点击 / 互动** | 释放时总位移 `< 15 px` 且无子控件锁定 | 触发模块内按钮点击、笑虾虾轻触气泡等 | `100–160 ms` 按压缩放/色阶反馈 |

### 3.2 触摸仲裁优先级矩阵（防误触锁定）

1. **P0 子控件独占锁（完全阻断页面切换与上滑设置）**：
   - **语音助手**：按住中央 Push-to-Talk 麦克风按钮（`PRESSED` → `RELEASED`）期间，即使手指轻微偏移也严禁触发左右切页或上滑设置。
   - **股票行情**：打开 6 位股票代码数字键盘遮罩时，锁定全球横向滑动；仅允许键盘点击或「取消」退出。
   - **系统设置**：拖动亮度/音量滑条时，锁定纵向下滑退出；设置列表未滚动到顶部（`scroll_top > 0`）时，向下滑优先用于列表回滚，不直接关闭设置。
2. **P1 方向锁定滑动**：在非锁定态按下并拖过死区（`15 px`）后按 `1.5×` 比例锁定主轴（横向切页或纵向上滑设置）。
3. **P2 轻触与 IMU 物理交互**：笑虾虾页面在总位移 `< 15 px` 释放时触发开心交互/短气泡（如 `早晨好`、`哈哈~`、`你来啦`）；IMU 摇晃检测仅在笑虾虾处于当前前台激活页时响应。

---

## 4. 2.16 英寸字体可读性规范（1:1 实寸验收）

1:1 实寸验收样本图：[typography_audit_480.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/previews/typography_audit_480.png)。

| 信息层级 | 规范字号（LVGL 实际 px） | 字重建议 | 示例 |
|---|---:|---|---|
| **主数字 / 时间 / 指数点位** | `56–64 px` | Bold 700 / Tabular | `09:42`、`3348.26` |
| **核心次级数值（温度 / 涨跌）** | `36–52 px` | Semibold 600–700 | `26°`、`▲ +28.45 +0.86%` |
| **页面 / 指数标题 / 核心提示** | `30–34 px` | Bold 700 | `上证指数`、`系统设置`、`按住说话` |
| **中文正文 / 气泡 / 语音摘要** | `26–28 px` | Medium–Semibold | `早晨好`、`明天多云 19°~26°` |
| **交互标签 / 城市 / 日期** | `24–26 px` | Medium–Semibold | `广州`、`12月1日 周二`、`亮度` |
| **次要状态 / 代码副标** | `22 px` | Medium 500 | `SSE:000001`、`实时 14:32` |
| **最低辅助下限（硬性底线）** | **`20 px`（硬性下限）** | Medium–Semibold | `离线缓存`、`延迟行情 · 14:15` |

- **硬性禁令**：全部页面严格禁止 `< 20 px` 文本（本项目已通过渲染脚本正则全量校验，所有页面最小字号 `>= 20 px`）。
- **文字数量上限**：标题 `2–6` 字、普通标签 `2–4` 字、操作提示 `4–8` 字；语音长回答由音频播报，屏幕最多展示 `1–2` 行简短摘要。

---

## 5. 各模块交付画面与触控尺寸汇总

总览画板：[showcase_complete_ui.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/previews/showcase_complete_ui.png) · 主四屏横向序列：[showcase_main_4_modules.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/previews/showcase_main_4_modules.png)。

| 模块 / 状态 | 交付文件 | 核心设计要点与触控热区 |
|---|---|---|
| **模块一：笑虾虾** | [01_mascot_home.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/01_mascot_home.png)<br>[01_mascot_bubble.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/01_mascot_bubble.png) | `348×348 px` 角色主体居中占屏；左上 `Lv.3` 轻量胶囊（`48 px` 高）；轻触后弹出 `早晨好` 简洁短气泡；无常驻长文字 |
| **模块二：天气与日历** | [02_weather_main.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/02_weather_main.png)<br>[02_calendar_main.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/02_calendar_main.png)<br>[weather_themes_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/previews/weather_themes_gallery.png) | 默认进入 Weather（方形大圆角 + 7 种天气渐变，左对齐 `广州市天河区` / `96 px` 温度 / 矢量天气 / `最高 最低`）；同屏单击（`180 ms` 淡入淡出）切换 Calendar（深墨青底 + `70 px` 公历 + `星期` + 真实农历 + 玉色宜 / 朱砂忌），无 Tab 或多余按钮 |
| **模块三：股票行情** | [03_market_main.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/03_market_main.png)<br>[03_market_qcom.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/03_market_qcom.png)<br>[market_states_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/previews/market_states_gallery.png) | 极简三行高级股票小组件（详见 [MARKET_UI_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/MARKET_UI_SPEC.md)）：首行名称/代码+状态（默认 `上证指数 000001`，兼容美/港如 `高通 QCOM`），中间 `88–104 px` 等宽大价格，底行 `34 px` 涨跌；A/港红涨绿跌、美股绿涨红跌、平盘灰；点击首行唤起 [03_market_keypad_v2.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/03_market_keypad_v2.png) 锁定切页 |
| **模块四：笑虾虾（语音）** | [04_voice_v2_idle.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/04_voice_v2_idle.png)<br>[04_voice_v2_listening.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/04_voice_v2_listening.png)<br>[04_voice_v2_thinking.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/04_voice_v2_thinking.png)<br>[04_voice_v2_speaking.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/04_voice_v2_speaking.png)<br>[voice_states_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/previews/voice_states_gallery.png) | 沿用笑虾虾角色与脸部表情（详见 [VOICE_ASSISTANT_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/VOICE_ASSISTANT_SPEC.md)）：`IDLE` / `LISTENING`（声波零转录）/ `THINKING`（curious 表情）/ `SPEAKING`（2–3 行 `28–36 px` 核心答案摘要 + 按住打断）/ `SUCCESS`（happy 表情）/ `ERROR`（友好中文提示与 TTS 失败保留正文） |
| **独立上滑：系统设置** | [05_settings.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/screens/05_settings.png) | 顶部下拉条 + `56×56 px` 返回按钮 + `30 px` 标题；`68 px` 高亮度/音量滑条行 + `2×2`（每块 `~214×102 px`）大砖块覆盖 `Wi-Fi`、`息屏`、`电量`、`关于/系统信息` |
