> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# ANYUE Pixel Buddy — 固件重构主迁移方案（FIRMWARE_REFACTOR_MIGRATION）

> **项目代号**：ANYUE Pixel Buddy — Xiaoxiaxia Edition  
> **视觉与详细模块设计来源**：[`assets/ui_redesign/docs/`](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/UI_REDESIGN_SPEC.md)（含 [UI_ARCHITECTURE_MIGRATION_PLAN.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/UI_ARCHITECTURE_MIGRATION_PLAN.md)、[WEATHER_CALENDAR_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/WEATHER_CALENDAR_SPEC.md)、[MARKET_UI_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/MARKET_UI_SPEC.md)、[VOICE_ASSISTANT_SPEC.md](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/docs/VOICE_ASSISTANT_SPEC.md)）

---

## 1. 新旧架构模块映射

| 维度 | 旧版 V1 基线 | 新版 Xiaoxiaxia Edition 目标 |
|---|---|---|
| **顶层外壳与导航** | `ui_hw_baseline` 48px 顶栏 + `ui_shell` 52px 底 Tab（`480×380`） | 无顶栏、无 Tab 栏；**4 个 `480×480` 全屏线性横向轮播页** + 统一 `ui_gesture` / `ui_navigation` / `ui_page` 生命周期 + 底部 4 点被动指示 |
| **系统设置入口** | 顶栏右上角 `46×36` 小齿轮 + 英文列表 | **任意主屏上滑 `Δy <= -60 px` 呼出**，滚动在顶部时下滑退出或大返回键退出；保留原主屏状态 |
| **模块一：吉祥物** | `ui_pet` + `xiaoyue_sheet.bin`（小悦机器人） | **笑虾虾（广式虾饺）**，复用 `assets/mascot/xiaoxiaxia/` 6 情绪动画，独立 `pet_state` 状态机 + 轻触/摇晃/低电/息屏暂停 |
| **模块二：天气日历** | 旧版多卡片 `ui_clock_weather` | **Weather & Calendar 单击切换双模式**：Weather 7 色动态渐变（`96px` 温度、默认广州）↔ Calendar 深墨青（公历/星期/1900–2100 离线农历/权威宜忌） |
| **模块三：股票行情** | 占位卡片 | **极简三行**：名称+代码+状态 / `88–104 px` 等宽大价格 / `34 px` 涨跌（A/港红涨绿跌、美绿涨红跌、平盘灰）、无 K 线、代码键盘锁定切页 |
| **模块四：语音助手** | 占位卡片 | **笑虾虾语音（Voice-First）**：`IDLE / LISTENING / THINKING / SPEAKING / SUCCESS / ERROR`，**零转录/零聊天气泡**、按住说话与播报打断、`POST /v1/assistant/turn` 裸 WAV + 结构化摘要 |
| **字体与主题** | 分散字号（含 `12/16/18 px`） | 统一 `ui_theme` + Noto Sans SC 子集体系，**原则禁止 `< 20 px` 文本**（核心数字 `48–104 px`、正文 `26–28 px`、标签 `24–26 px`） |

---

## 2. 分阶段执行顺序与验收标准（Stage 0–7）

| 阶段 | 范围与核心交付 | 独立验收门禁 | 提交约定 |
|---|---|---|---|
| **Stage 0** | 创建 `refactor/xiaoxiaxia-product-v1`；完成 `REFACTOR_BASELINE.md`、`FIRMWARE_REFACTOR_MIGRATION.md`；同步 `AGENTS.md` / `PRODUCT_SPEC.md` / `HANDOFF.md` / `BACKEND_API.md` | 主机单测 PASS；基线无破坏 | `refactor: establish new product spec and baseline` |
| **Stage 1** | 实现 `ui_page`、`ui_gesture_logic`、`ui_gesture`、`ui_navigation`、`ui_theme`、`ui_shell`、无顶栏 `ui_hw_baseline`、滑条手势锁与上/下滑动画 `ui_settings`，全屏适配 `ui_pet` / `ui_clock_weather` + Market/Voice 占位与主机单测 | 主机单测 PASS + `idf.py -B build_clean build` PASS + 内存统计记录 | `refactor: introduce four-page UI shell` |
| **Stage 2** | 接入 `assets/mascot/xiaoxiaxia/` 构建脚本与 SPIFFS/PSRAM 帧管线，替换小悦为笑虾虾 6 状态动画、轻触气泡、QMI8658 摇晃、低电与息屏暂停（不覆盖 `xiaoyue_pack/`） | 编译 PASS + 资源完整性校验 + PSRAM/SRAM 实测 | `feat: migrate digital pet to xiaoxiaxia mascot` |
| **Stage 3** | 重构 `ui_weather_calendar` 双模式（`api_weather_t` 扩展 `temp_max_c/min_c`、7 天气渐变、1900–2100 确定性农历、`calendar_service` 权威宜忌与 `Asia/Shanghai` 零点刷新） | 主机农历/解析单测 PASS + 编译 PASS | `feat: add weather calendar dual-mode page` |
| **Stage 4** | 实现 `market_service` + `ui_market`（三行排版、A/港/美涨跌色、实时/延迟/缓存/休市区分、`SSE:000001` 默认、代码输入键盘手势锁） | 主机行情解析单测 PASS + 编译 PASS | `feat: simplify market quote page` |
| **Stage 5** | 扩展 `api_client` 裸 `audio/wav` 上传；实现 `audio_service` / `voice_service` / `ui_voice` 笑虾虾全状态机、2–3 行摘要、TTS 播报打断与允许动作白名单确认 | 语音状态机单测 PASS + 编译 PASS | `feat: redesign voice assistant interface` |
| **Stage 6** | 完成全中文大砖块 `ui_settings` 重构与电源/Wi-Fi/音量/亮度/息屏/续航/诊断深度整合，回归 AXP2101 与 PWR Key 逻辑 | 编译 PASS + 电源边界自检 | `refactor: integrate settings and power manager` |
| **Stage 7** | 大字号 CJK 字库全量升级、ESP-NETIF 多路 SNTP + PCF85063 双向同步 + 天气 V1.1 契约/参考网关 + 日历独立状态解耦、真机核对清单 | 编译 PASS + 全量主机与网关单测 PASS + 真机验收清单 | `test: integrate sntp rtc weather gateway and calendar` |

---

## 3. 内存、Flash 与回滚保护策略

1. **Flash / SPIFFS 分区预算**：基于 `partitions.csv`（`factory = 8 MB`，`storage = 7 MB` SPIFFS，`nvs = 24 KB`）。Stage 1 保持零额外 Flash 膨胀；Stage 2–5 将大尺寸笑虾虾动画与扩展生僻字库优先放至 `7 MB` SPIFFS，并升级核心数字/常用 CJK 字体控制 `.rodata` 在 `factory` 安全水位（< 70%）。
2. **内部 DMA SRAM 红线**：`board_display.c` 已固定采用 **20 行内部 DMA 单缓冲（19.2 KB）**；禁止在全屏对象启用 `opa_layered`（会额外吃掉 460 KB），禁止用 LVGL 软件实时缩放像素大图，所有 300px+ 图片帧一律在 PSRAM 单缓冲就地解码。
3. **回滚策略**：每个 Stage 必须在增量测试和 `idf.py -B build_clean build` 通过后单独提交；任一 Stage 发生异常可直接 `git revert` 到上一稳定阶段提交，绝不使用破坏性重置或删除历史分支。
