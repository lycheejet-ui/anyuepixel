> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# ANYUE Pixel Buddy — 固件重构基线核查报告（REFACTOR_BASELINE）

> **基线分支**：`refactor/xiaoxiaxia-product-v1`（基于 `feat/brand-anim-v2` @ `572e975`）  
> **核查日期**：2026-12-01  
> **核查原则**：全部结论均逐一对照当前磁盘源码实测确认，不直接沿用历史文档声明。

---

## 1. Git 与工作区基线

- **基线提交**：`572e975`（`fix(display): use internal DMA draw buffer and 0-brightness DISPON to prevent OOM and garbled boot`）
- **当前活动分支**：`refactor/xiaoxiaxia-product-v1`
- **工作区状态**：已跟踪源码 100% 干净（`git diff --stat` 为空）；未跟踪文件仅为已完成视觉 QA 的资产目录 `assets/`（`assets/mascot/xiaoxiaxia/` 与 `assets/ui_redesign/`）及原始 IP PDF `广府点心双人IP · 笑虾虾与笑包包.pdf`。

---

## 2. 当前真实代码架构与依赖关系

```text
app_main.c
 ├── Board / BSP (ESP-IDF 6.0.2 + Waveshare BSP 2.0.1 + LVGL 9.6.0 + esp_lvgl_adapter 0.6.4 + qmi8658 2.0.2)
 │    ├── board_display.c   (CO5300 480×480 QSPI AMOLED + CST9220; 20行内部DMA单缓冲, 0亮度DISPON)
 │    ├── board_pmu.cpp     (AXP2101 E-Gauge SOC, PWRON 短/长按事件, 系统断电)
 │    ├── board_rtc.c       (PCF85063ATL, 共享 I2C GPIO14/15)
 │    ├── board_imu.c       (QMI8658 6轴传感器, 10 Hz 摇晃采样)
 │    ├── board_audio.c     (ES8311 + ES7210 双麦, 音量/静音与功放 GPIO46)
 │    └── board_keys.c      (GPIO18 用户按键)
 ├── Shared Services
 │    ├── settings_store.c  (NVS "settings": 亮度/音量/静音/息屏超时/city_id)
 │    ├── power_manager.c   (ACTIVE/DISPLAY_OFF/SYSTEM_POWER_OFF, 关机前 pet_state_flush + 回滚)
 │    ├── pet_state.c       (宠物状态机, 30s 节流异步 NVS 持久化)
 │    ├── wifi_manager.c    (STA 状态机, 后台扫描/重连防竞争)
 │    ├── time_sync.c       (开机从 RTC 恢复系统时间 + SNTP CST-8 校时回写 RTC)
 │    ├── api_client.c      (强制 HTTPS + CA Bundle 校验, 8KB 上限)
 │    ├── json_util.c       (espressif/cjson 封装, 类型/边界校验与 UTF-8 清理)
 │    ├── weather_logic.c   (纯 C 天气 JSON 解析、30m/90m 缓存状态机)
 │    └── weather_service.c (异步后台天气任务)
 └── UI Layer (LVGL 9.6.0, 均持 board_display_lock())
      ├── ui_hw_baseline.c  (创建 48px 顶栏 + 启动 ui_shell + 硬件诊断页)
      ├── ui_shell.c        (创建 52px 底部 4 Tab 栏 + 480×380 中部视口 + 占位页)
      ├── ui_fonts.c        (font_anyue_title_22 → font_anyue_cjk_18 → montserrat_18 + binfont 预留)
      ├── ui_pet.c          (小悦 xiaoyue_sheet.bin 7× 展开至 PSRAM 336×336)
      ├── ui_clock_weather.c(旧版 480×380 多卡片时钟天气)
      ├── ui_settings.c     (旧版英文设置列表覆盖层)
      ├── ui_wifi.c         (Wi-Fi 扫描与密码输入面板)
      └── ui_splash.c       (yuexianxing_anyue_pack_v2 开机 4.2s / 关机 3.9s A8 掩膜动画)
```

---

## 3. 功能完成度与构建/实机验证状态

| 模块 / 能力 | 完成度 | 验证状态 |
|---|---|---|
| 硬件/开关机/网络底座及冷启修复 | 完成 | Hardware PASS（`0357180`/`572e975` 实机验证）；RTC/Weather **Unit Test PASS** |
| Stage 1：四模块全屏 Shell 与手势仲裁 | 完成 (`4ecfe7c`) | Compile PASS（`3,247,904 B` / DIRAM `125,281 B`）；**Unit Test PASS** (`test_ui_gesture_and_nav`)；Hardware NOT RUN |
| **Stage 2：笑虾虾吉祥物迁移** | 完成 (`fc8225c`) | Compile PASS（`4,062,112 B` / DIRAM `124,657 B`）；**Unit Test PASS** (`test_mascot_pack_and_state`)；Hardware NOT RUN |
| **Stage 3：天气与日历双模式（`ui_weather_calendar`）** | 完成 (`beb287f`) | Compile PASS（`3,477,920 B` / 59% 空闲 / DIRAM `124,849 B`）；**Unit Test PASS** (`test_weather_calendar_stage3`)；Hardware NOT RUN |
| **Stage 4：极简三行股票行情（`ui_market`）** | 完成 (`026ad33`) | Compile PASS（`3,536,000 B` / 58% 空闲 / DIRAM `125,553 B`）；**Unit Test PASS** (`test_market_stage4`)；Hardware NOT RUN |
| **Stage 5：笑虾虾语音助手（`ui_voice` + 裸 WAV）** | 完成 (`0819977`) | Compile PASS（`3,546,224 B` / 58% 空闲 / DIRAM `126,049 B`）；**Unit Test PASS** (`test_voice_stage5`)；Hardware NOT RUN |
| **Stage 6：全中文大砖块 Settings 与电源整合（`ui_settings` + `power_logic`）** | 完成 (`1663525`) | Compile PASS（`3,548,160 B` / 58% 空闲 / DIRAM `126,049 B`）；**Unit Test PASS** (`test_power_settings_stage6`)；Hardware NOT RUN |
| **Stage 7：高分 CJK 字库升级、静态/内存审计与真机核对清单** | **完成** | **Compile PASS**（0 project warnings；接入 `24/30/34/88 px` 四档高分字库 + `18 px` 全 GB2312 兜底后 `anyue_pixel_buddy.bin` **`3,764,240 B`（`0x397010`）**，8 MB `factory` **55% 空闲**，`DIRAM` **`126,177 / 341,760 B`（`36.92%`）** 余 `215,583 B`）；**Unit Test PASS**（8 套全过）；**Static Analysis PASS**（0 `opa_layered`、0 `lv_image_set_scale`、100% 高分 UI 字符覆盖）；真机待按 [HARDWARE_VERIFICATION_CHECKLIST.md](file:///Users/JethroLai/agy-test/anyuepixel/HARDWARE_VERIFICATION_CHECKLIST.md) 烧录验收（Hardware NOT RUN） |

---

## 4. 已知技术债源码复核清单（对应需求 §6）

1. **`pet_state.c` 30 秒 NVS 节流与关机落盘**：**已修复（`ee1f0b6`）**。`pet_state.c:39,332` 按 `SAVE_MIN_INTERVAL_US = 30s` 由独立低优先级任务 `save_task` 异步提交，且 `power_manager.c:299` 在关机动画前调用 `pet_state_flush()`。
2. **`time_sync.c` 启动从 RTC 恢复系统时间**：**已修复（`ee1f0b6`）**。`time_sync.c:101,200` 在 `time_sync_init()` 中校验并调用 `settimeofday()` 恢复有效硬件 RTC 时间。
3. **`wifi_manager.c` 扫描结束状态覆盖与切网竞争**：**已修复（`ee1f0b6`）**。`wifi_manager.c:117-130` (`finish_scan_state`) 根据 `s_is_connected` / `s_retry` 正确恢复状态；`s_suppress_disc` (`wifi_manager.c:63,223-230`) 屏蔽切网前主动断开造成的误重连。
4. **`IP_EVENT_STA_GOT_IP` 联动 SNTP 同步**：**已修复（`ee1f0b6`）**。`wifi_manager.c:293` 在获取 IP 后立即调用 `time_sync_request()`。
5. **冷启动白屏、亮闪与 SPI DMA 分配 OOM（需求 §7）**：**已修复（`0357180` + `572e975`）并经实机确认**。`board_display.c` 已采用 `0x51=0x00` 暗态初始化、`{0x29, 0, 120}` + GRAM 全黑清零与 `use_psram = false`（20 行内部 DMA 单缓冲 19.2 KB）。
6. **待重构 UI 债务（Stage 1 起解决）**：
   - `ui_hw_baseline.c`（48 px 顶栏）与 `ui_shell.c`（52 px 底 Tab 栏）挤占为 `480×380`，需全面改造为全屏 `480×480` 线性横滑轮播 + 上滑 Settings。
   - `ui_pet.c` 本地 `PET_SWIPE_MIN_PX = 36` 与全局横向滑屏冲突，需交由统一 `ui_gesture` 仲裁器管理；进入 `DISPLAY_OFF` 时需由 `ui_shell` 显式调用当前活跃页 `suspend()` 暂停一切页面定时器。
   - 全系统 `< 20 px` 英文/小号字体与旧英文设置文案，需经 `ui_theme` 与分级 CJK 字库逐阶段升级。

---

## 5. 稳定性分层边界

- **严禁轻易修改的稳定底座**：`ESP32-S3-Touch-AMOLED-2.16/`（只读官方仓库）、`main/board/*`（含 `board_display.c`、`board_pmu.cpp` 等全部引脚/I2C/I2S/DMA 驱动）、`main/services/*`（电源/NVS/Wi-Fi/RTC/HTTP/JSON/天气后台逻辑）以及 `main/ui/ui_splash.c` + `yuexianxing_anyue_pack_v2/` + `xiaoyue_pack/`（归档只读）。
- **明确迁移/替换模块**：`ui_hw_baseline` 顶栏（移除）、`ui_shell`、新建 `ui_navigation / ui_gesture / ui_gesture_logic / ui_page / ui_theme`、`ui_pet` → `ui_mascot`、`ui_clock_weather` → `ui_weather_calendar`、`ui_market`、`ui_voice`、`ui_settings`、字体生成脚本 `tools/gen_cjk_fonts.py`。
