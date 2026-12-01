# ANYUE Pixel Buddy — Weather & Calendar 双模式模块设计规范

> 所属模块：四个全屏主模块之**第二模块**（`480×480` 2.16 英寸 CO5300 AMOLED）  
> 核心交互：**同屏单击切换 Weather（默认） ↔ Calendar**，零 Tab、零底部导航栏、零多余切换按钮。

---

## 1. 模块定位与双模式结构

- 原 `Clock & Weather` 模块升级为 **Weather & Calendar（天气与日历）**，与 `笑虾虾`、`股票行情`、`语音助手` 共同构成四个线性滑动切换的 `480×480` 全屏页面。
- 模块内部包含两种互斥显示状态，共用同一个全屏容器：
  1. **Weather（天气界面，设备开机/重启默认态）**：以 iPhone 方形天气小组件的大圆角左对齐构图为灵感，升级为具备悦先行色彩与光影层次的多天气动态渐变视觉。
  2. **Calendar（日历界面）**：深墨青底 + 暖白 + 香槟金 + 玉色/朱砂红的现代科技雅致日历小组件，聚焦当日公历、星期、真实农历与黄历宜忌。
- 运行期内切换至其他主模块再返回时，保留用户当前会话最后停留的显示模式；设备重启后默认回到 Weather。

---

## 2. Weather 界面规范与七天气动态背景表

### 2.1 四层精简信息结构（`weather_*.png`）

卡片尺寸 `464×464 px`（居中置于 `#0B1620` 纯黑 AMOLED 画布，`border-radius: 46px`），内部左对齐四层信息，**严禁增加**空气质量、湿度、风速、紫外线、降雨概率或大段天气描述：

1. **第一层（左上）：城市 / 区域** — `广州市天河区` + 白色定位箭头图标，`28 px` Semibold（默认城市严格遵循项目配置 `guangzhou`，长地名采用智能缩短/省略号，不缩小字号）。断网/数据过期仅在右上角呈现精简琥珀点 `缓存` 徽标（`20 px`）。
2. **第二层（主焦点）：当前温度** — `20°`，`96 px` Light（`font-weight: 300`），轻盈通透，数字第一眼可辨。
3. **第三层（中下）：定制矢量天气图标 + 简短描述** — `54–58 px` 统一柔和质感彩色矢量图标（禁止系统 Emoji）+ `28 px` Semibold 短词（`晴` / `多云` / `阴` / `中雨` / `雷阵雨` / `小雪` / `晴夜`）。
4. **第四层（底部）：当日最高 / 最低温** — `最高 26°   最低 19°`，`26 px` Medium（标签 80% 不透明度、数值 100% 不抢主温度焦点）。

### 2.2 七种天气动态渐变配色（实寸画廊见 [weather_themes_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/previews/weather_themes_gallery.png)）

| 天气态 | 代表文件 | 主渐变色阶（Linear 142°–155°） | 光影与氛围点缀 |
|---|---|---|---|
| **晴天** | [weather_sunny.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_sunny.png) | `#1E74CF` → `#3E9CE6` → `#E7A854` | 右上角柔润暖阳金琥珀光晕 |
| **多云（主视觉）** | [weather_cloudy.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_cloudy.png) | `#33587A` → `#567B9C` → `#8BA6BF` | 右侧柔银薄雾光晕 + 淡暖反光 |
| **阴天** | [weather_overcast.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_overcast.png) | `#2B3D4B` → `#435969` → `#5E7886` | 石板蓝灰 + 低饱和青柔光 |
| **雨天** | [weather_rainy.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_rainy.png) | `#0F2B46` → `#184D6B` → `#2C6F7F` | 右侧 22% 透明细腻斜向雨丝 |
| **雷雨** | [weather_thunder.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_thunder.png) | `#1B1E42` → `#2F3868` → `#4B5680` | 克制闪电暖金微芒光晕 |
| **雪天** | [weather_snowy.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_snowy.png) | `#274D6E` → `#44779C` → `#74A4C4` | 左侧保持充足对比度，右侧飘雪柔焦光斑 |
| **夜间** | [weather_night.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_night.png) | `#0D1538` → `#1B275C` → `#3B2D66` | 午夜靛蓝紫晕 + 零星微光星点 |
| **离线缓存态** | [weather_cached.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/weather_cached.png) | 延续对应天气渐变 | 右上角克制 `缓存` 胶囊（`20 px`），不堆文字 |

---

## 3. Calendar 界面视觉规范

主视觉文件：[calendar_today.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/calendar_today.png) · 降级态：[calendar_no_almanac.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/calendar_no_almanac.png)

- **独立雅致配色（不与天气背景混用）**：
  - 背景：`linear-gradient(155deg, #101E25 0%, #152B34 52%, #0D1920 100%)`（深墨青渐变）+ 右上微弱香槟金光晕（`rgba(226, 198, 141, 0.11)`）+ 细腻香槟金框线（`rgba(226, 198, 141, 0.22)`）。
  - 公历主日期（`70 px` Medium）：暖白色 `#FAF6EE`（例如 `12月1日`）。
  - 星期（`32 px` Semibold）：香槟金 `#E2C68D`（例如 `星期二`）。
  - 农历（`28 px` Medium）：温润象牙灰 `#D8D2C5`（例如经 1900–2100 农历算法精确算出的 `农历十月廿三`）。
  - 黄历宜忌（两行精简，最多各列 2–3 项关键词，`23–25 px`）：
    - **宜**：玉色 `#8AD4B5`（底 `rgba(126, 200, 169, 0.16)`、描边 `rgba(126, 200, 169, 0.48)`）。
    - **忌**：克制朱砂红 `#E0877B`（底 `rgba(217, 120, 108, 0.16)`、描边 `rgba(217, 120, 108, 0.48)`）。
  - **无冲煞、方位、时辰、生肖等杂项，不做成传统大红大绿民俗挂历。**

---

## 4. 切换交互与手势优先级

分镜图见 [weather_calendar_transition.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/previews/weather_calendar_transition.png)，全局流图见 [interaction_flow.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/diagrams/interaction_flow.png)。

- **单击切换**：在释放手指且累计移动 `< 15 px`、未触发水平或垂直方向锁时，执行 Weather ↔ Calendar 切换，过渡时长 **`180 ms`（规格范围 `160–220 ms`）**，采用轻量交叉淡入淡出（可伴随 `≤ 12 px` 轻柔位移）。
- **与全局滑动完全隔离**：
  - `|Δx| >= 50 px` 且 `|Δx| >= 1.5|Δy|` → 向左滑进入「股票行情」、向右滑返回「笑虾虾」。
  - `Δy <= -60 px` 且 `|Δy| >= 1.5|Δx|` → 呼出「系统设置」。
  - 任何达到滑动阈值或被方向锁接管的触摸事件，在 `LV_EVENT_RELEASED` 时**绝不触发**单击切换。
- **低功耗动画原则**：不运行高频背景动画循环，Weather 图标或渐变仅随状态变更平滑过渡；Calendar 文字静止零晃动。

---

## 5. 字体尺寸与字库覆盖检查清单

1:1 实寸验收样本图：[typography_weather_calendar_480.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/previews/typography_weather_calendar_480.png) · 真机暗底预览：[device_preview_dark_oled.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/previews/device_preview_dark_oled.png)。

| 界面元素 | 规范字号 | 本设计取值 | 必须覆盖中文字符范围 |
|---|---:|---:|---|
| 天气当前温度 | `84–100 px` | `96 px` | `0-9 - °`（Light/Regular 轻盈字重） |
| 公历日期 | `64–76 px` | `70 px` | `0-9 月 日` |
| 星期 | `30–34 px` | `32 px` | `星期一 二 三 四 五 六 日` |
| 城市位置 | `26–28 px` | `28 px` | 常见省市区名（含 `广州市天河区` 等高频城市与区名） |
| 天气描述 | `26–30 px` | `28 px` | `晴 多云 阴 小中大暴雨 雷阵雨 雪 雾霾 沙尘 夜` |
| 农历日期 | `26–28 px` | `28 px` | `农历 闰 正二三四五六七八九十冬腊 月 初 廿 三十` |
| 最高 / 最低温 | `24–28 px` | `26 px` | `最高 最低 0-9 - °` |
| 黄历宜忌 | `22–26 px` | `23–25 px` | `宜 忌 暂未同步 ·` 及标准黄历高频词库 |

---

## 6. 数据与正确性契约

### 6.1 天气数据契约（基于现行 [api_contract.h](file:///Users/JethroLai/agy-test/anyuepixel/anyue-pixel-buddy/main/services/api_contract.h#L35-L44)）

- 现行 `weather_service` 已提供 `city`（默认 `guangzhou`）、`city_name`、`condition`、`icon`（如 `04d` / `01n`）、`temp_c`、`updated_at` 与 `weather_status_t`（`OK` / `OFFLINE` / `STALE` / `ERROR`）。
- **所需增量字段**：向后兼容扩展 `/v1/weather` JSON 与 `api_weather_t`，增加 `int16_t temp_max_c`、`int16_t temp_min_c`（若旧网关暂未返回或缺失，可标记 `has_range = false` 留空 `--°`，严禁在 UI 代码写死固定高低温）。
- **动态背景映射**：依据 `icon` 昼夜后缀（`n` 夜间 → `NIGHT`，白天按代码映射 `SUNNY / CLOUDY / OVERCAST / RAINY / THUNDER / SNOWY`）自动选择配色方案。

### 6.2 日历与黄历数据契约

- **时区与跨零点刷新**：固定遵循 `Asia/Shanghai`（`CST-8`）；UI 侧以 1 Hz / 分钟对齐检查本地 `tm_yday` 变化，一旦跨越 `00:00:00` 即自动重算公历、星期、农历与黄历。
- **确定性农历引擎（离线 100% 可靠）**：固件内嵌入经校验的 **1900–2100 年（201 年）香港天文台位掩码查表**（仅约 `604 B` Flash，MIT/公有数学算法），无需联网即可毫秒级换算任意公历日至精确农历与闰月，本阶段已在渲染脚本中通过多个已知春节日期交叉校验（例如 `2026-12-01` → `农历十月廿三`）。
- **权威黄历宜忌源**：
  - 严禁由大模型临时编造黄历内容。
  - 推荐通过后端新增权威日历接口 `/v1/calendar?date=YYYY-MM-DD&tz=Asia/Shanghai` 下发结构化极简宜忌（或随 `storage` SPIFFS 下发经权威历书校验的多年期紧凑二进制日历表，例如 2025–2035 年每日一条仅十余字节）。
  - 若当日黄历数据尚未拉取或不可用，界面必须呈现如 [calendar_no_almanac.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/weather_calendar/screens/calendar_no_almanac.png) 所示的克制降级提示，**绝不伪造宜忌**。
