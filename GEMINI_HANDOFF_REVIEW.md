> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# ANYUE PIXEL BUDDY — 接手代码审查与工程状态核查报告（GEMINI_HANDOFF_REVIEW）

> **审查日期**：2026-11-30  
> **工作目录**：`/Users/JethroLai/anyuepixel`（核心固件工程：`anyue-pixel-buddy/`）  
> **基准提交**：`main` @ `52f868b4dcc123877c9221838038298d21bac7b0`（与 `origin/main` 完全同步）  
> **审查原则**：本阶段仅执行只读代码审查与 `ESP-IDF v6.0.2` 离线构建验证，**不修改现有文档与固件源码、不创建开发分支、不执行烧录或擦除 Flash**；严格区分「编译 PASS」与「硬件实机 PASS」。

---

## 1. 审查概览与 Git 仓库真实状态

- **本地 Git 仓库**：
  - 当前分支：`* main`，指向 `52f868b`（`docs: 新增 HANDOFF.md 交接说明`），工作区干净。
  - 上游远端：`origin` (`https://github.com/lycheejet-ui/anyuepixel.git`)，`refs/heads/main` 同样位于 `52f868b4dcc123877c9221838038298d21bac7b0`。
  - 历史本地分支：`pr-1`（`0f5d1ee`）、`pr1-fix`（`bd5c811`），对应 PR #1（已通过 `1ff9e41` 合并进 `main`）。
- **官方参考仓库 `ESP32-S3-Touch-AMOLED-2.16/`**：
  - 按 `.gitignore` 规则不入主仓，保持只读完整（仅检测到 macOS Finder 生成的未跟踪 `.DS_Store`）。
- **角色统一命名核查**：
  - 在 `anyue-pixel-buddy/main/` 下全量检索已废弃工作名「安小巡」「小跃」，结果均为 **0 处**。固件源码与素材均已统一为 **「小悦（Xiaoyue）」**。

---

## 2. ESP-IDF v6.0.2 构建验证与资源占用实测

### 2.1 工具链与构建目录状态

- **激活环境**：`source ~/.espressif/tools/activate_idf_v6.0.2.sh`
- **实测版本**：`ESP-IDF v6.0.2`，目标芯片 `esp32s3`
- **构建命令**：`cd anyue-pixel-buddy && idf.py -B build_clean build`
- **默认 `build/` 目录核查**：实测确认 `build/CMakeCache.txt` 不存在而 `build/build.ninja` 残留，确实处于 `HANDOFF.md` 第 8 节记录的半删除状态。后续统一禁止执行 `idf.py fullclean`，保持使用 `idf.py -B build_clean build`。
- **编译结果**：**PASS（退出码 `0`）**，全工程 **0 编译错误、0 编译警告**（仅有上游 IDF v6 Kconfig 常见提示，无应用代码警告）。

### 2.2 已解析依赖组件版本（`dependencies.lock` & 构建输出共 23 项）

| 组件 | 解析版本 | 说明 |
|---|---|---|
| `idf` | `6.0.2` | ESP-IDF 基线 |
| `waveshare/esp32_s3_touch_amoled_2_16` | `2.0.1` | 官方板级 BSP（Apache-2.0） |
| `lvgl/lvgl` | `9.6.0` | LVGL 图形库（MIT） |
| `espressif/esp_lvgl_adapter` | `0.6.4` | LVGL 适配与锁管理 |
| `waveshare/qmi8658` | `2.0.2` | 六轴 IMU 驱动（Apache-2.0） |
| `waveshare/esp_lcd_touch_cst9217` | `2.0.0` | 触摸控制器驱动 |
| `espressif/esp_lcd_co5300` | `2.2.0` | QSPI AMOLED 驱动 |
| `espressif/esp_codec_dev` | `1.5.11` | 音频编解码抽象（ES8311/ES7210） |
| `espressif/freetype` | `2.15.0` | 随 `esp_lvgl_adapter` 自动引入，当前未启用 |
| 本地组件 `components/XPowersLib` | 仓库内联 | AXP2101 PMU 驱动（MIT） |
| **JSON 解析组件（核查结论）** | **无** | **ESP-IDF v6.0.2 内置组件树与当前工程 `build_components` 均未包含 `json` / `cJSON`**（IDF v6 已将 cJSON 移至组件注册表 `espressif/cjson`） |

### 2.3 Flash / DIRAM / PSRAM 实测占用

通过 `idf.py -B build_clean size` 与 `esp_idf_size --archives` 实测数据如下：

- **镜像体积（Flash）**：
  - `anyue_pixel_buddy.bin`：`0x1dfb50` 字节（约 1,964,880 B；`idf size` 统计 `Total image size: 1,964,765 bytes`），占 `factory` 分区（`8M` / `0x800000`）约 **23%**，剩余 **`0x6204b0`（77% 空闲）**。
  - `bootloader.bin`：`0x57e0` 字节，剩余 `0x2820`（**31% 空闲**）。
  - Flash Code (`.text`)：`941,048 B`；Flash Data：`795,544 B`（`.rodata` `795,272 B`，`.appdesc` `256 B`，`.tdata` `16 B`）。
  - 其中 `esp-idf/main/libmain.a` 占 Flash **`613,576 B`**（主要为 `EMBED_FILES` 嵌入的 `ui/assets/xiaoyue_sheet.bin` `516,096 B` 及 `ui/assets/img_brand_logo.c`）。
- **内部 SRAM（DIRAM）**：
  - 已用 **`249,609 B / 341,760 B`（73.04%）**，静态剩余 **`92,151 B`**。
  - 细分：`.text`（IRAM）`204,527 B`（59.85%）、`.data` `22,582 B`（6.61%）、`.bss` `21,472 B`（6.28%）、`.vectors` `1,028 B`（0.30%）。
  - 主要 DIRAM 占用项（Top 7）：
    1. `liblvgl__lvgl.a`：**`108,082 B`**（`sdkconfig.defaults` 开启了 `CONFIG_LV_ATTRIBUTE_FAST_MEM_USE_IRAM=y`）
    2. `libspi_flash.a`：`18,691 B`
    3. `libpp.a`（Wi-Fi）：`18,574 B`
    4. `libesp_hw_support.a`：`12,787 B`
    5. `libnet80211.a`（Wi-Fi）：`12,503 B`
    6. `libfreertos.a`：`10,054 B`
    7. `libphy.a`：`8,490 B`
    - 注：`libmain.a` 仅占 `2,792 B` DIRAM。
- **PSRAM（8 MB Octal @ 80 MHz）**：
  - `sdkconfig` 已开启 `CONFIG_SPIRAM=y`、`CONFIG_SPIRAM_MODE_OCT=y`、`CONFIG_SPIRAM_SPEED_80M=y`、`CONFIG_SPIRAM_XIP_FROM_PSRAM=y`、`CONFIG_SPIRAM_FETCH_INSTRUCTIONS=y`、`CONFIG_SPIRAM_RODATA=y`、`CONFIG_SPIRAM_USE_MALLOC=y`（`ALWAYSINTERNAL=16384`，`RESERVE_INTERNAL=32768`）。
  - `ui_pet.c` 动态申请 336×336 RGB565 帧缓冲 **`225,792 B`**（位于 PSRAM）。
  - 注意：`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC` 当前尚未启用，TLS 握手缓冲默认走内部堆分配策略。
- **RTC 内存**：
  - RTC SLOW：`36 / 8,192 B`（0.44%）；RTC FAST：`24 / 8,192 B`（0.29%）。

---

## 3. 逐模块源码完成度与实机验证状态

> **关键结论**：截至 `52f868b`，工程全部已有代码均**仅通过编译验证（Compile PASS）**，**尚未进行任何物理开发板烧录与硬件实机测试（0% Hardware PASS）**。

| 层级 | 文件 / 模块 | 代码实际状态 | 编译状态 | 实机状态 | 核查细节 |
|---|---|---|---|---|---|
| 平台入口 | `main/app_main.c` | 已完成 | PASS | 未测 | NVS → 显示/亮度 → PMU/RTC/IMU/Audio/Keys → `power_manager` → `pet_state` → `wifi_manager`/`time_sync`/`api_client` → `ui_hw_baseline` + 开机动画 |
| 硬件层 | `main/board/board_display.c` | 已完成 | PASS | 未测 | 复用 `bsp_display_start()`，直接用 `esp_lv_adapter_lock(timeout_ms) == ESP_OK` 规避 BSP `2.0.1` 返回值反转；支持息屏暂停/恢复 LVGL |
| 硬件层 | `main/board/board_pmu.cpp` | 已完成 | PASS | 未测 | 复用 `bsp_i2c_get_handle()` 挂载 AXP2101 (`0x34`)，禁用 TS 引脚以保证无 NTC 电池可充电，设 6s 长按兜底关机，配置 `ANYUE_FAULT_INJECT_SHUTDOWN_FAIL` 测试宏 |
| 硬件层 | `main/board/board_rtc.c` | 已完成 | PASS | 未测 | 复用共享 I²C 挂载 PCF85063ATL (`0x51`)，读写 24 小时制时间与 OS 完整性标志位 |
| 硬件层 | `main/board/board_imu.c` | 已完成 | PASS | 未测 | `#undef M_PI` 兼容 IDF v6；复用共享 I²C 挂载 QMI8658 (`0x6B`)，8G / 500Hz / m/s² 输出 |
| 硬件层 | `main/board/board_audio.c` | 已完成 | PASS | 未测 | ES8311 DAC + ES7210 ADC (16kHz/16bit/2ch)，含解静音恢复音量、128ms 880Hz 测试音、单次麦克风 RMS 采样；尚无连续录音缓冲导出接口 |
| 硬件层 | `main/board/board_keys.c` | 已完成 | PASS | 未测 | `GPIO18` 上拉输入 + 50ms 消抖轮询作为 PWR 键备用/辅助开关 |
| 服务层 | `main/services/settings_store.c` | 已完成 | PASS | 未测 | NVS `anyue_cfg` 读写与范围校验（亮度 10~100、音量 0~100、静音、超时 30~900s），未变更不写 Flash |
| 服务层 | `main/services/power_manager.c` | 已完成 | PASS | 未测 | 150ms 轮询 PMU/GPIO18 按键、约 1.95s 采样 SOC/VBAT、EMA 续航估算（≥10 分钟且下降 ≥2% 才输出，否则“估算中”）、息屏、6s 关机动画+断电+失败完整回滚 |
| 服务层 | `main/services/wifi_manager.c` | 已实现（有缺陷） | PASS | 未测 | 独立 `wifi_mgr` worker 任务、扫描按 RSSI 排序、连接/断开/清除凭据、指数退避重连（上限 6 次）；**存在已连接扫描覆盖状态等缺陷**（见第 5 节） |
| 服务层 | `main/services/time_sync.c` | 部分完成 | PASS | 未测 | 默认 `CST-8` + `pool.ntp.org`，SNTP 同步成功后异步定时器写回 PCF85063；**缺少启动时从有效 RTC 恢复系统时钟**（见第 5 节） |
| 服务层 | `main/services/api_client.c` | 已完成 JSON 传输 | PASS | 未测 | 强制 `https://` + `esp_crt_bundle_attach`，支持 GET / JSON POST、8s 超时、3 次 429/5xx 退避重试；尚无原始二进制 WAV POST |
| 服务层 | `main/services/api_contract.h` | 部分完成 | PASS | — | 定义 `/v1/weather`、`/v1/market/*`、`/v1/assistant/turn` 路径与定点数结构；**`api_weather_t` 缺少 `city_name` 字段** |
| 服务层 | `main/services/pet_state.c` | 已实现（节流失效） | PASS | 未测 | 反应优先级（互动 > 低电 <15% > 睡眠 90s > 眨眼 4~9s > 待机）、10 分钟心情衰减、独立低优先级 NVS 写任务；**每次互动直接 `request_save()` 绕过了 30s 节流** |
| 界面/素材 | `main/ui/ui_splash.c` + `img_brand_logo.{c,h}` | 已完成 | PASS | 未测 | 程序化 A8 掩码（52 KB Flash），开机 4.0s / 关机 3.6s（`_Static_assert` 校验）、链式淡出规避同 `exec_cb` 抢占、无 `opa_layered`、支持 `abort`/`settle` |
| 界面/素材 | `main/ui/ui_pet.c` + `pet_anim_data.{c,h}` + `xiaoyue_sheet.bin` | 已完成 | PASS | 未测 | 13 组动画 / 49 帧、`516,096 B` ARGB8888 精灵表已嵌入 Flash；软件 7× 最近邻展开至 336×336 RGB565 PSRAM 缓冲；轻触/滑动/10Hz IMU 摇晃已接入 |
| 界面 | `main/ui/ui_hw_baseline.c` | 基线版已完成 | PASS | 未测 | 顶部状态栏（时间/Wi-Fi/电量/设置）+ 宠物主视图 + 隐藏硬件诊断面板；**尚无应用路由** |
| 界面 | `main/ui/ui_settings.c` / `ui_wifi.c` | 已完成 | PASS | 未测 | 系统设置抽屉、Wi-Fi 列表/键盘输入密码（密码不打印日志）、立即息屏/关机触发、诊断面板入口 |
| 规划应用 | Clock & Weather / Market / 小悦语音 / App Router | **未开始** | — | — | 下一阶段起按 `feat/clock-weather` → `feat/market` → `feat/xiaoyue-voice` 依次落地 |

---

## 4. 文档与实际源代码不一致清单

| 编号 | 位置与行号 | 文档描述 | 实际源码 / 仓库事实 | 处理建议 |
|---|---|---|---|---|
| 1 | `README.md` 第 15、21 行 | 「第三阶段：已完成（开关机动画；宠物形象素材就绪待接入）」及「数字宠物的精灵渲染尚未接入」 | 同文件第 17 行写「数字宠物 已完成」，且 `c4cc3cf` 已完整接入 `ui_pet.c`、`pet_state.c`、`xiaoyue_sheet.bin` | 确认真实状态后清理 `README.md` 过时描述 |
| 2 | `README.md` 第 63 行 | 开机动画素材存储格式「必须在三者中择一并实测」 | PR #1 已定案并实现程序化 A8 掩码动画（约 52 KB） | 同步更新为已落地现状 |
| 3 | `README.md` 第三方依赖表（第 42–51 行） | 未列出 `waveshare/qmi8658` 与 `espressif/esp_lvgl_adapter` | `idf_component.yml` 与 `dependencies.lock` 已正式锁定 `waveshare/qmi8658 2.0.2`（Apache-2.0）与 `espressif/esp_lvgl_adapter 0.6.4` | 补充完整依赖表及许可证 |
| 4 | `HANDOFF.md` 第 4、71 行 | 称当前 `main` 位于 `c4cc3cf` | `main` 与 `origin/main` 实际 HEAD 为 `52f868b`（提交 `HANDOFF.md` 本身） | 下一阶段更新 `HANDOFF.md` 时顺带修正 |
| 5 | `AGENTS.md` 第 6 节第 3 条 | 描述宠物通过 `lv_image_set_offset_x/y` + `lv_image_set_antialias(obj, false)` 渲染并缩放 | `ui_pet.c` 实测规避 LVGL 小条带 malloc 性能陷阱，改为最近邻 7× 展开至 RGB565 PSRAM 帧缓冲（`HANDOFF.md` §6 已解释） | `AGENTS.md` 属于核心规则不擅自覆盖，可在 `HANDOFF.md` 继续明确以 `ui_pet.c` 实现为准 |
| 6 | `services/api_contract.h` 第 34–42 行 vs `BACKEND_API.md` 第 48 行 | `BACKEND_API.md` 与交接规格 8.4 节均要求天气接口包含 `city_name` | `api_weather_t` 结构体缺少 `city_name` 字段 | 在 `feat/clock-weather` 中补齐 `city_name` 字段 |

---

## 5. 代码审查发现的技术债与隐患（按优先级分级）

### P0（影响内存安全、功能正确性或后续交付）

1. **内部 DIRAM 静态占用已达 73.04%（仅余 `92,151 B`）**：
   - `sdkconfig` 中设置了 `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768`，扣除系统 DMA/Wi-Fi 保留池后，可供动态内部栈/DMA/网络使用的余量仅约 60 KB；`liblvgl__lvgl.a` 因 `CONFIG_LV_ATTRIBUTE_FAST_MEM_USE_IRAM=y` 单独占用了 `108,082 B` DIRAM。
   - 接入 HTTPS（mbedTLS 会话）、Clock & Weather、Market 与语音助手后内部 SRAM 存在耗尽风险；建议后续评估开启 `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` 并在实机观测最小内部堆水位。
2. **零硬件实机验证（0% Hardware PASS）**：
   - AXP2101 E-Gauge SOC/充电与 PWRON 短/长按事件、VBUS 下关机行为及 `shutdown_rollback()`、PCF85063 断电走时保持、QMI8658 `4.0 m/s²` 摇晃阈值、ES8311/ES7210 音质与底噪、CO5300 显示帧率均停留在源码与编译层，亟需首轮实机验证清单落地。
3. **`pet_state.c`（第 344、357、370 行）绕过 30 秒 NVS 节流**：
   - `pet_state_tick()` 虽按 `SAVE_MIN_INTERVAL_US`（30s）节流，但 `pet_state_on_tap()`、`pet_state_on_swipe()`、`pet_state_on_shake()` 末尾直接调用 `request_save()`，导致每次轻触/滑动/摇晃都立即触发 `nvs_commit()`，违背 `AGENTS.md` 保护 Flash 寿命约束；同时 `power_manager.c` 关机前未调用 `pet_state_flush()`。
4. **`time_sync.c` 缺少开机从 PCF85063 RTC 恢复系统时钟**：
   - 当前仅在 SNTP 同步后把时间写入硬件 RTC；开机离线或重启后未读取 `board_rtc_get_time()` 并通过 `settimeofday()` 恢复 POSIX 系统时间，导致离线重启时 `time_sync_is_valid()` 始终为 `false`（直接影响 Clock & Weather 验收项 10）。
5. **`wifi_manager.c` 状态机与校时联动缺陷**：
   - `do_scan()`（第 351 行）扫描结束时无条件 `s_state = WIFI_MGR_STATE_IDLE`，若在已连接状态打开 Wi-Fi 面板触发扫描，`connected` 会被错误置为 `false` 直到下次断连/重连。
   - `do_connect()`（第 375–395 行）先清 `s_user_disconnect = false` 再调用 `esp_wifi_disconnect()`，在异步事件时序下可能诱发一次多余重连竞争。
   - `IP_EVENT_STA_GOT_IP`（第 229 行）未触发 `time_sync_request()`，首次无网启动后若后续联网，可能需等待较长 SNTP 默认轮询周期才校时。

### P1（影响 Clock & Weather 与后续主应用落地）

6. **ESP-IDF v6.0.2 无内置 `cJSON`**：须决定引入 `espressif/cjson`（MIT）或使用零依赖极简解析器。
7. **缺少中文字库**：当前 UI 全部使用 LVGL 内置 Montserrat 字体（无汉字字形）；而 `time_sync_state_name()` 已返回中文，后续天气描述/城市名、股票名称、待办提醒均必须支持中文显示。
8. **缺少应用路由与非活跃界面降功耗暂停机制**：`ui_hw_baseline.c` 将 `ui_pet` 写死在主屏且 `refresh_timer_cb` 每 500ms 持续轮询 RTC/IMU；接入多应用后需实现轻量切换壳并暂停隐藏页面的刷新与 IMU 采样。
9. **`api_client.c` 尚不支持原始二进制 WAV POST**：Next 3 语音助手需在不重写 HTTPS 客户端的前提下扩展 `api_client_post_binary()`（或分块流式上传）。
10. **NVS 分区仅 24 KB（`0x6000`）**：Next 3 语音助手的待办、提醒与记事持久化必须使用 7 MB `storage`（SPIFFS）分区。

### P2（低优先级整理项）

11. `CONFIG_ANYUE_DEFAULT_CITY_ID`（`"guangzhou"`）已定义于 `Kconfig.projbuild`，尚无业务代码读取。
12. `ui_pet.c` 背景色为 `#0B162C`，与品牌资产暗色 `#0B1620` 存在细微色差（`pet_bg` 与 `brand_bg` 待确认是否刻意区分或统一）。
13. 精灵包中 `found` / `route` / `done` 3 组动画当前在 `pet_state.c` 中尚未绑定触发场景（可在语音助手/巡检状态反馈时复用）。

---

## 6. 严禁修改的基线代码与资产

1. `ESP32-S3-Touch-AMOLED-2.16/`：Waveshare 官方参考仓库（严格只读）。
2. `anyue-pixel-buddy/partitions.csv`：保留 `nvs (24KB)`、`phy_init`、`factory (8MB)`、`storage (SPIFFS 7MB)` 原分区表。
3. `anyue-pixel-buddy/main/idf_component.yml` 与 `anyue-pixel-buddy/dependencies.lock` 中的固定版本基线（`IDF v6.0.2`、`BSP 2.0.1`、`LVGL 9.6.0`、`esp_lvgl_adapter 0.6.4`、`qmi8658 2.0.2`）。
4. `anyue-pixel-buddy/main/CMakeLists.txt`：禁止添加显式 `REQUIRES`（避免破坏 `XPowersLib` 等默认依赖），保留 `-Wno-attributes`。
5. `anyue-pixel-buddy/main/board/*`：已核实引脚定义、共享 I²C1 (`GPIO14/15`)、`board_display.c` 锁规避、`board_pmu.cpp` 禁用 TS 与 6s 长按关机、`board_imu.c` `#undef M_PI`、`GPIO16` 不作为 PWR 键、`GPIO0` 不复用。
6. `anyue-pixel-buddy/main/ui/ui_splash.c`、`tools/gen_brand_assets.py`、`ui/assets/img_brand_logo.{c,h}` 及 `power_manager.c` 关机失败回滚逻辑：禁止改为 PNG 序列帧、禁止对全屏对象使用 `opa_layered`、禁止手改生成的 `.c` 文件。
7. `xiaoyue_pack/`、`logo_anim_pack/` 原始素材与 `ui_pet.c` 的 PSRAM 最近邻整数倍放大方案（禁止改回 `lv_image_set_scale`）。
8. 架构选型：**严禁迁移或引入 ESP-Brookesia**；**V1 严禁增加游戏或游戏中心**。

---

## 7. 下一阶段实施计划：`feat/clock-weather`（Clock & Weather）

待项目负责人确认以下决策后，从最新 `main` (`52f868b`) 创建分支 `feat/clock-weather` 推进：

### M7.1 基础设施修补与轻量应用路由
- 在 `time_sync.c` 启动时读取 `board_rtc_get_time()`：若 `integrity_ok == true` 且时间合理（`>= TIME_SYNC_VALID_EPOCH`），结合当前 `CST-8` 时区通过 `settimeofday()` 恢复系统时钟。
- 修复 `wifi_manager.c`（`IP_EVENT_STA_GOT_IP` 触发 `time_sync_request()`；扫描结束后恢复此前连接状态；修正切网重连竞争）。
- 修复 `pet_state.c` 严格遵守 30 秒 Flash 写入节流，并在 `power_manager.c` 关机前触发 `pet_state_flush()`。
- 引入轻量应用路由（`ui_app_router` / 底部轻量导航胶囊或页面容器），承载 Digital Pet 与 Clock & Weather 切换，切换至后台时暂停 `ui_pet` 定时器与 IMU 轮询；完整保留顶部状态栏、`ui_settings`、`ui_wifi` 与隐藏诊断面板。

### M7.2 契约补齐与天气服务（`services/weather_service.{h,c}`）
- 补齐 `services/api_contract.h` 中 `api_weather_t.city_name`（与 `BACKEND_API.md` 对齐）。
- 接入经确认的 JSON 解析模块，解析 `/v1/weather?city_id=...`。
- 实现 `weather_service`：默认读取 `CONFIG_ANYUE_DEFAULT_CITY_ID`（`"guangzhou"`），支持城市配置持久化（NVS `anyue_cfg`）；独立后台刷新（建议 30 分钟间隔），缓存最近一次有效天气，区分 `VALID` / `STALE`（过期）/ `OFFLINE` / `ERROR` 状态，严禁在 UI Task 发起请求。

### M7.3 Clock & Weather 桌面伴侣 UI（`ui/ui_clock_weather.{h,c}`）
- 适配 480×480 深蓝黑底 + 悦先行品牌红 + 科技青桌面伴侣界面（非普通手机卡片风格），包含：
  - 超大数字时钟 `HH:MM`（含可选秒数）、公历年月日与星期；未校时 / RTC 异常明确提示。
  - 当前城市中文名、天气图标、中文天气描述、当前温度、体感温度、相对湿度、数据更新时间、离线/过期状态标记。
  - 迷你「悦先行」品牌标识与「小悦」像素状态角标，以及城市切换入口。

### M7.4 单元测试、构建与文档同步
- 编写主机侧纯 C 单元测试，覆盖第 8.5 节全部 10 项测试要求（正常 JSON、缺失字段、错误城市 ID、HTTP 4xx、HTTP 5xx、Wi-Fi 断开、HTTPS 证书错误、缓存有效、缓存过期、设备重启后 RTC 恢复）。
- 执行 `idf.py -B build_clean build` 与 `size`，核实新增代码与字库后的 DIRAM/Flash 余量。
- 更新 `HANDOFF.md` 与 `README.md`，推送 `feat/clock-weather` 并提交 PR（不擅自合并 `main`）。

---

## 8. 开工前需确认的 2 项技术决策

1. **JSON 解析方案**：
   - **方案 A（推荐）**：在 `idf_component.yml` 引入官方托管组件 `espressif/cjson`（MIT 许可，约 15–20 KB Flash，极小栈/堆占用，后续 Market 与 Voice Assistant Function Calling 可直接复用）。
   - **方案 B**：自研零依赖极简字段提取器（零第三方组件，但后续解析小悦语音嵌套 JSON 扩展成本高）。
2. **中文字体显示方案**：
   - **方案 A（推荐）**：构建期用工具生成精简 LVGL CJK 子集字库（如常用简体汉字 1,000–3,500 字 + 常用天气/股票/系统词表，分 16px/24px 等所需字号放入 Flash `.rodata`；当前 `factory` 分区还剩 `6.05 MB`，字体确定性最高、零 SPIFFS 依赖且不增加运行期内部堆抖动）。
   - **方案 B**：启用已拉取的 `espressif/freetype 2.15.0` 并把 TTF 字体烧录至 7 MB SPIFFS `storage` 分区（字形最全，但首次烧录需打包 `storage.bin` 且需预留 FreeType 缓存内存）。
