# ANYUE Pixel Buddy — Market 极简高级股票小组件设计规范

> 所属模块：四个全屏主模块之**第三模块**（`480×480` 2.16 英寸 CO5300 AMOLED）  
> 核心原则：**三行信息、大号价格、市场习惯色彩表达涨跌、简洁而有设计感**——非证券交易终端，严禁绘制任何价格曲线或堆砌金融指标。

---

## 1. 整体视觉语言与版式结构

- **统一硬件容器**：与 Weather & Calendar 共用相同的 `464×464 px` 圆角方形小组件结构（居中置于 `#0B1620` 纯黑 AMOLED 画布，`border-radius: 46px`），保留底部 `4` 点被动页码指示条（第 `3` 点高亮为 `#ED0006`）。
- **高级暗墨松岩质感**：采用低饱和哑光深松岩渐变 `linear-gradient(155deg, #192624 0%, #141E1E 54%, #101718 100%)` 与 `1px solid rgba(255,255,255,0.11)` 微弱亮边，延续参考图 `股票界面.png` 的克制高级感；**严禁整个背景随涨跌大片变红或变绿**。
- **严格三行纵向留白排版（左右安全边距 `34 px`）**：
  1. **第一行（股票名称 + 代码 + 右侧紧凑状态）**：
     - 左侧：主名称（`30 px` Semibold `#F5F3EC`，如 `上证指数` / `高通` / `腾讯控股`）+ 交易代码（`24 px` Medium `#8C9896`，如 `000001` / `QCOM` / `00700`），形成清晰主次。
     - 右侧：无框极简状态标识（`20 px`），将 **实时 / 延迟 / 休市 / 缓存 / 离线** 自然融入第一行，绝不另起区块。
  2. **第二行（当前价格，全屏绝对视觉中心）**：
     - 轻盈几何无衬线字重（`font-weight: 300`）+ **等宽数字（Tabular Numerals）**，确保数字跳动时宽度零抖动、小数点清晰锐利。
     - 价格位数自适应字号（详见第 3 节），确保 `480×480` 实寸内绝不裁切。
  3. **第三行（涨跌额与涨跌幅整体）**：
     - 如 `+28.45 (+0.86%)` 或 `−2.15 (−1.24%)`，`34 px` Medium，等宽数字、正负号清楚，作为一个整体紧跟价格下方。

---

## 2. 交易市场涨跌颜色规范

颜色仅作用于第三行涨跌数据，采用克制高雅、高对比但绝不刺眼荧光的色阶（画廊对比见 [market_states_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/previews/market_states_gallery.png)）：

| 交易市场 | 上涨颜色 | 下跌颜色 | 平盘（`0.00`） |
|---|---|---|---|
| **中国 A 股**（如 `SSE:000001`、`SSE:600519`） | **红涨** 珊瑚红 `#E86B6F` | **绿跌** 翡翠青绿 `#4DC496` | 中性灰 `#9CA6B0` |
| **香港股市**（如 `HKEX:00700`） | **红涨** 珊瑚红 `#E86B6F` | **绿跌** 翡翠青绿 `#4DC496` | 中性灰 `#9CA6B0` |
| **美国股市**（如 `NASDAQ:QCOM`） | **绿涨** 翡翠青绿 `#4DC496` | **红跌** 珊瑚红 `#E86B6F` | 中性灰 `#9CA6B0` |

---

## 3. 字体规范与价格位数自适应

1:1 `480×480` 字体与位数实寸验收图：[typography_market_480.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/previews/typography_market_480.png) · 真机暗底预览：[device_preview_dark_oled.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/previews/device_preview_dark_oled.png)。

| 信息层级 | 规范字号 | 实际/自适应策略 |
|---|---:|---|
| **第二行 · 当前价格** | `88–104 px`（长价自适应降档） | `≤ 6` 字符（如 `170.73`、`412.60`）用 **`96 px`**；`7` 字符（如 `3348.26`）用 **`88 px`**；`≥ 8` 字符用 `78 px`，保证 `396 px` 内宽完全不裁切 |
| **第三行 · 涨跌额与百分比** | `30–36 px` | 统一 **`34 px`** Tabular Numerals |
| **第一行 · 股票名称** | `26–32 px` | **`30 px`** Semibold `#F5F3EC` |
| **第一行 · 交易代码** | `24 px` | **`24 px`** Medium `#8C9896` |
| **第一行 · 实时/延迟等状态** | `20 px` | **`20 px`**（硬性遵循全局 `≥ 20 px` 底线） |

---

## 4. 明确禁止清单

- 禁止 K 线图、折线图、迷你走势图（Sparkline）、成交量柱状图。
- 禁止显示开盘价、最高/最低价、市盈率、市值、新闻列表、公司介绍或多股同屏列表。
- 禁止卡片内套卡片、复杂分隔线与交易终端式装饰元素。

---

## 5. 数据契约、五种状态与交互保持

- **真实数据绑定（对应 [api_contract.h](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/services/api_contract.h#L49-L67)）**：
  - 默认关注标的：`SSE:000001`（`上证指数`），并支持任意 A 股 6 位代码及现有网关可解析的美/港股代码（`/v1/market/lookup?code=...` 与 `/v1/market/quote?instrument=...`）。
  - 涨跌色按 `api_quote_t.instrument` 前缀（`SSE:`/`SZSE:`/`HKEX:` vs `NASDAQ:`/`NYSE:` 等）与 `api_quote_t.change` 符号自动判定。
  - 状态优先级在第一行右侧紧凑呈现：断网无更新显示 `● 缓存`/`● 离线`（琥珀点 `#E6A94A`）、`!market_open` 显示 `休市`、`delayed == true` 显示 `● 延迟`、正常交易实时数据显示 `● 实时`（绿点 `#4EC89B`）。
  - 行情轮询刷新时仅局部更新数字文本（等宽数字无水平位移抖动），禁止重建容器引起闪屏。
- **股票代码输入保留（[market_keypad.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_keypad.png)）**：
  - 点击第一行股票名称/代码大热区（`≥ 280×56 px`）即可唤起极简数字键盘遮罩，输入期间调用 `ui_shell_set_gesture_lock(true)` 彻底锁定左右滑屏切换。

---

## 6. 全量 Market 交付画面清单

| 画面 | 文件路径 | 说明 |
|---|---|---|
| 上证指数 · A股红涨 | [market_sse_up.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_sse_up.png) | 默认页，红涨 `3348.26`，`● 实时` |
| 上证指数 · A股绿跌 | [market_sse_down.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_sse_down.png) | 绿跌 `3312.40`，`● 延迟` |
| 上证指数 · 平盘休市 | [market_sse_flat.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_sse_flat.png) | 平盘中性灰 `0.00 (0.00%)`，`休市` |
| 高通 QCOM · 美股红跌 | [market_qcom_down.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_qcom_down.png) | 呼应参考图 `170.73`，美股红跌 |
| 高通 QCOM · 美股绿涨 | [market_qcom_up.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_qcom_up.png) | 美股绿涨 `174.92` |
| 腾讯控股 00700 · 港股红涨 | [market_hk_up.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_hk_up.png) | 港股红涨 `412.60`，`● 延迟` |
| 缓存 / 离线态 | [market_cached_offline.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_cached_offline.png) | 第一行融入 `● 缓存` 提示 |
| 极简代码输入键盘 | [market_keypad.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/market/screens/market_keypad.png) | 点击首行唤起，锁横向滑屏 |
