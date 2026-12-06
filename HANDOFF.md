> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# 交接说明（HANDOFF）

> 给接手的开发者 / AI：先读本文件，再读 `AGENTS.md`、`PRODUCT_SPEC.md`、`REFACTOR_BASELINE.md` 与 `FIRMWARE_REFACTOR_MIGRATION.md`。
> 最后更新：2026-12-01，分支 `refactor/xiaoxiaxia-product-v1`（基于 `feat/brand-anim-v2` `572e975`）。

---

## 1. 一句话状态

硬件底座、`yuexianxing_anyue_pack_v2` 开关机动画及**冷启动白屏/亮闪/SPI DMA OOM 修复（`0357180` + `572e975`）已完成且经实机验证通过（Hardware PASS）**；网络基础、`time_sync`、`espressif/cjson`、`weather_service` 已完成并通过主机单测。当前正式进入 **ANYUE Pixel Buddy — Xiaoxiaxia Edition（Stage 0–7）** 固件重构阶段，旧版「小悦」机器人、顶栏与底部 Tab 栏按 `FIRMWARE_REFACTOR_MIGRATION.md` 分阶段升级为「笑虾虾」全屏四模块手势系统。

---

## 2. 构建环境与实测资源

```bash
# ESP-IDF v6.0.2 已安装，但不在 PATH，必须用 EIM 激活脚本
source ~/.espressif/tools/activate_idf_v6.0.2.sh

cd anyue-pixel-buddy
idf.py build                      # 增量构建（注意：默认 build/ 若曾半删除请改用 build_clean）
idf.py -B build_clean build       # 全新构建（见下方陷阱 7）

# 主机侧纯 C 单元测试（无需硬件）
./tests/host/run_tests.sh
```

- 目标芯片：ESP32-S3，16 MB Flash / 8 MB PSRAM
- 分区：`factory` 8 MB、`storage` SPIFFS 7 MB、`nvs` **仅 24 KB**
- 当前固件（**Weather API + 自动校时 + 日历联通实测**）：`anyue_pixel_buddy.bin` **`4,469,696 B`（`0x4433c0`）**（`idf size` `Total image size: 4,469,577 B`），`factory` 8 MB 分区占用 53%，**剩余 `3,918,912 B`（`0x3bcc40`，47% 空闲）**
- 内部 SRAM（**DIRAM**）：**`127,345 / 341,760 B`（`37.26%`，静态剩余 `214,415 B`）** —— 已关闭 `LV_ATTRIBUTE_FAST_MEM_USE_IRAM` 与 `ESP_WIFI_IRAM_OPT` 并启用 `SPIRAM_TRY_ALLOCATE_WIFI_LWIP` / `MBEDTLS_EXTERNAL_MEM_ALLOC`，为 BSP QSPI AMOLED 的 48 KB 连续 DMA 弹跳缓冲留出充裕空间
- `sdkconfig.h` 关键配置已核验：`CONFIG_LWIP_SNTP_MAX_SERVERS=4`、`CONFIG_ANYUE_NTP_SERVER="ntp.tencent.com"`、`CONFIG_ANYUE_API_BASE_URL=""`、`CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=1`、`CONFIG_LV_FONT_FMT_TXT_LARGE=1`、`CONFIG_LV_USE_FONT_COMPRESSED=1`
- 笑虾虾分帧资源包（Flash `.rodata`）：`xiaoxiaxia_pack.bin` **`794,624 B`（`776.0 KB`）**，同时驱动吉祥物首页（320×320）与语音助手化身（160×160 下采样）
- 字体资源占用（全部位于 Flash `.rodata`，`0 B` DIRAM；高分 24/30/34/88 px 优先，18 px 完整 GB2312 兜底防缺字）：
  - `font_anyue_cjk_18.c`（18px 完整 6,763 字 GB2312 + 标点 + ASCII 兜底）：**`808,227 B` 位图**（7,639 码点）
  - `font_anyue_body_24.c`（24px 高分正文）：**`90,470 B` 位图**（633 码点，100% 静态 UI 覆盖）
  - `font_anyue_title_30.c`（30px 高分标题）：**`121,989 B` 位图**（633 码点，100% 静态 UI 覆盖）
  - `font_anyue_num_34.c` + `font_anyue_num_88.c`（34px 涨跌 + 88px 主大数字）：**`2,231 B` + `5,676 B` 位图**
- PSRAM 运行期图形缓冲：吉祥物首页单帧缓冲 `204,800 B` + 语音页笑虾虾 160×160 化身缓冲 `51,200 B`（录音 ≤ 256 KB / TTS ≤ 512 KB 按需在 PSRAM 申请并用后即释）

---

## 3. 代码地图

```
anyue-pixel-buddy/main/
├── app_main.c              启动编排：NVS → 设置 → 显示 → 外设 → 电源 → 宠物 → 网络 → 天气 → UI
├── Kconfig.projbuild       后端地址 / NTP / 默认城市
├── board/                  板级驱动（display / audio / imu / keys / pmu / rtc）
├── services/
│   ├── power_manager.c     电源状态机、息屏、关机前 pet_state_flush() 与失败回滚、续航估算
│   ├── settings_store.c    NVS：亮度 / 音量 / 静音 / 息屏超时 / 天气城市
│   ├── wifi_manager.c      STA 状态机、扫描/启停开关、连接、退避重连、GOT_IP 后联动 SNTP/天气/日历
│   ├── time_sync.c         开机读 PCF85063 恢复系统时间 + ESP-NETIF SNTP 4 路国内优先校时 + 阈值防抖回写 RTC + 通知日历刷新
│   ├── api_client.c        HTTPS 客户端（强制 https、CA 校验、X-Device-Id、可选 Bearer 鉴权）
│   ├── api_contract.h      后端接口路径与设备侧数据结构（含 city_name）
│   ├── json_util.{h,c}     统一 JSON 安全解析规范（espressif/cjson、UTF-8、边界校验）
│   ├── weather_logic.{h,c} 天气纯 C 逻辑（解析、缓存过期、HTTP 分类、状态机）
│   ├── weather_service.c   异步天气后台任务（30 分钟刷新、断网/错保留缓存、城市切换）
│   └── pet_state.c         宠物状态机、心情/等级、30 秒节流 NVS 持久化
└── ui/
    ├── ui_hw_baseline.c    顶栏（经校时时间 + Wi-Fi + 电量）+ 四应用 Shell + 诊断面板（按需轮询）
    ├── ui_shell.{h,c}      轻量四应用切换壳（小悦 / 天气 / 行情占位 / 语音占位）+ 定时器启停
    ├── ui_fonts.{h,c}      CJK 回退链（title_22 → body_18 → [binfont 预留] → montserrat_18）
    ├── ui_pet.c            宠物渲染（7× PSRAM 最近邻）、触摸手势、IMU 摇晃、后台暂停
    ├── ui_clock_weather.c  480×480 时钟与天气桌面伴侣 UI（含 2× 小悦头像与城市切换弹窗）
    ├── ui_settings.c       设置面板（亮度/音量/超时/电量/息屏/关机/Wi-Fi/诊断）
    ├── ui_wifi.c           Wi-Fi 扫描列表与密码键盘
    ├── ui_splash.c         品牌开关机动画
    └── assets/             生成的图像与字体资源（勿手工改；fonts/ 含 SIL OFL 1.1 许可）

tools/                      gen_brand_assets.py / gen_pet_assets.py / gen_cjk_fonts.py
tests/host/                 主机侧纯 C 单元测试（run_tests.sh）
```

---

## 4. 已完成（按里程碑）

| 里程碑 | 内容 | 提交 |
|---|---|---|
| 1 | 官方 LVGL 9 基线验证 | `afb370b` |
| 2 | BSP 硬件基线 + 电源管理 | `afb370b` |
| 3 | 品牌素材入库（小悦 13 组动画、悦先行动画包） | `44d4dbf` / `9ba16b7` |
| 4 | 开关机品牌动画 + 关机失败回滚 | PR #1 → `1ff9e41` |
| 5 | 网络基础：Wi-Fi / SNTP / 后端契约 / HTTPS 客户端 | `f03105e` |
| 6 | 数字宠物：渲染、手势、摇晃、状态持久化 | `c4cc3cf` |
| 7 | **M7.1–M7.4**：RTC 启动恢复、Wi-Fi/宠物节流修复；`espressif/cjson` + `json_util` + `weather_service`；Noto Sans SC CJK 字体、四应用轻量 Shell 与 Clock & Weather UI；主机单测与文档同步 | `ee1f0b6` / `a43eb81` / `a6a5795`（`feat/clock-weather`） |
| 7b | 实机 SPI DMA 内部内存优化（`sdkconfig.defaults` 关闭 LVGL/Wi-Fi IRAM，释放 +125 KB DIRAM）与真机启动验证 | `ec8ff45`（`feat/clock-weather`） |
| 8 | 开关机品牌动画素材切换为 `yuexianxing_anyue_pack_v2`（「悦先行 + 广州安粤」lockup、开机 4.2 s / 关机 3.9 s、薄荷绿高光 `#7CFFD6`）与冷启白屏/SPI DMA OOM 修复（`board_display.c` 20 行内部 DMA 单缓冲 + 零亮度 `DISPON`） | `8ed6b3f` / `0357180` / `572e975`（**实机冷启与开关机 PASS**） |

当前重构基线从 `572e975` 切出安全分支 `refactor/xiaoxiaxia-product-v1` 执行。

---

## 5. 未完成与重构阶段规划（见 `FIRMWARE_REFACTOR_MIGRATION.md`）

- **Stage 0（已完成 `1b3c1eb`）**：建立 `REFACTOR_BASELINE.md`、`FIRMWARE_REFACTOR_MIGRATION.md`，对齐全部产品与 API 文档。
- **Stage 1（已完成 `4ecfe7c`）**：移除 48px 顶栏与 52px 底 Tab 栏，落地 `ui_page` / `ui_gesture_logic` / `ui_gesture` / `ui_navigation` / `ui_theme` / `ui_shell` 全屏横向四页轮播与上/下滑 Settings 覆盖层（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 2（已完成 `fc8225c`）**：笑虾虾吉祥物全面迁移——`xiaoxiaxia_pack.bin` + `mascot_logic.{h,c}` + `ui_mascot.{h,c}` 全屏视图（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 3（已完成 `beb287f`）**：Weather & Calendar 双模式页面迁移并回收 `xiaoyue_sheet.bin`（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 4（已完成 `026ad33`）**：极简三行股票行情模块迁移（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 5（已完成 `0819977`）**：笑虾虾语音助手迁移（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 6（已完成 `1663525`）**：全中文大砖块 Settings 与电源深度整合（**Compile PASS**、**Unit Test PASS**、**Hardware Test NOT RUN**）。
- **Stage 7（已完成）**：2.16 寸高对比度大字体排版（Noto Sans SC 500/600 22–96px，`test_font_pipeline_guard` + `--check-nocompress` 0 像素差异）、全中文大触控交互升级、ESP-NETIF 多路 SNTP + PCF85063 双向同步 + Weather V1.1 适配器与参考后端网关 (`backend/weather-gateway/`) 集成；**Compile PASS**、`Host & Gateway Unit Test PASS`、**Hardware Test NOT RUN**（待注入网关地址/凭据与真机验证）。

---

## 6. 已知陷阱（都踩过，务必先看）

1. **不要给 `main` 组件加 `REQUIRES`**。ESP-IDF 对 `main` 的默认行为是「依赖全部组件」，一旦显式写 `REQUIRES` 就会覆盖该行为，导致 `XPowersLib.h` 等找不到。需要新依赖时直接 include，靠默认规则即可。

2. **`.gitignore` 的 `*.bin` 会忽略素材**。已为 `anyue-pixel-buddy/main/ui/assets/*.bin` 加白名单；新增素材目录时要照做。

3. **LVGL 9 的动画会被顶掉**：`lv_anim_start` 会移除「同对象 + 同 `exec_cb`」的既有动画（`lv_anim.c: remove_concurrent_anims`），与时间区间无关。同一属性要做「先淡入后淡出」，必须在淡入完成回调里链式启动。

4. **全屏 `opa_layered` 会申请约 460 KB 图层缓冲**。淡入淡出请用逐对象 `image_opa` + 背景 `bg_opa`/`bg_color`。

5. **不要用 `lv_image_set_scale` 放大像素画**。LVGL 软件变换的 `MAX_BUF_SIZE` 只有 3840 字节，336 宽的 ARGB8888 输出每次只处理 2 行，一帧要上百次 malloc。正确做法见 `ui_pet.c` / `ui_clock_weather.c`：帧变化时手动最近邻展开到 PSRAM 帧缓冲。

6. **A8 图像必须配 `image_recolor`**。LVGL 对 A8 走的是「用 recolor 作为绘制色」的分支，不设颜色会画成黑色。详见 `ui_splash.c`。

7. **`idf.py fullclean` 在本机会被安全钩子拦截**（批量删除保护，阈值 50 文件），导致 `build/` 处于半删除状态。改用 `idf.py -B build_clean build` 做等效的干净构建。

8. **向他人 fork 的 PR 分支推送**：本仓库遇到过 `maintainerCanModify=true` 的 PR，此时可以直接 `git push https://github.com/<fork-owner>/anyuepixel.git HEAD:<branch>`，无需对方授权。推送前先 `git push --dry-run` 确认权限。

9. **网络调用与 JSON 解析不得在 UI 任务里做**。`api_client` / `wifi_manager` / `weather_service` 均为后台阻塞实现，JSON 解析须通过 `json_util` 在后台服务任务完成并立即释放 `cJSON` 树；UI 只读快照。

10. **NVS 只有 24 KB**。Wi-Fi 凭据 + 设置（含 `city_id`）+ 宠物状态共用，多网络或任务笔记不得塞进 NVS。

11. **ESP-IDF v6.0.2 内置树已无 `json` 组件**：已通过 `main/idf_component.yml` 引入官方 `espressif/cjson`（`1.7.19~2`），各业务模块统一调用 `services/json_util.h`。

12. **中文字库由 `tools/gen_cjk_fonts.py` 生成，禁止手工编辑 `.c`**：新增静态 UI 中文字符后运行脚本重新生成并核查覆盖率 100%；LVGL 内置 Montserrat 字体不含 `°`/`℃`，温度单位及中文标点须使用 `ui_font_body_18()`。

13. **Waveshare BSP 屏幕需 48 KB 连续内部 DMA 缓冲**：官方 BSP 将 LVGL 绘制缓冲放在 PSRAM（`480×50×2 = 48,000 B`），每次刷屏需 `spicommon_dma_setup_priv_buffer` 分配 48 KB 连续内部 DMA 弹跳缓冲。因此 `sdkconfig.defaults` 必须保持 `CONFIG_LV_ATTRIBUTE_FAST_MEM_USE_IRAM=n`、`CONFIG_ESP_WIFI_IRAM_OPT=n`、`CONFIG_ESP_WIFI_RX_IRAM_OPT=n`、`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` 与 `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`，避免内部 DMA 内存耗尽触发 `Draw bitmap failed: ESP_ERR_NO_MEM`。

---

## 7. 验证状态

| 项目 | 状态 |
|---|---|
| 全量编译（ESP-IDF v6.0.2） | **PASS**，0 error / 0 warning（项目代码） |
| 主机侧单元测试（`tests/host/run_tests.sh`） | **PASS**（RTC 恢复校验 + 天气 JSON / 错误 / 缓存过期 10 场景全过） |
| 中文字库静态 UI 覆盖率（`gen_cjk_fonts.py`） | **PASS**（100% 覆盖全部扫描 UI 字符） |
| 品牌字形还原（与原始 Logo 逐像素比对） | **PASS**，可见像素零丢失 |
| 宠物渲染（与 PIL 最近邻+合成逐位比对） | **PASS**，4 个单元零差异 |
| 开机/关机动画时长断言 | **PASS**（编译期 `_Static_assert`） |
| **所有实机功能** | **NOT TESTED**（从未烧录） |

烧录后优先验证：

1. 冷启动：v2 品牌动画 4.2 s（「悦先行 + 广州安粤」+ 薄荷绿高光）→ 四应用 Shell（默认宠物页）正常显示，中文字体清晰无 `□` 缺字；物理长按关机播放 3.9 s 动画并在纯黑画面稳定断电
2. 应用切换：底部四栏切换流畅，切出宠物页时后台动画/IMU 停止占用，切回立即恢复
3. 时钟与天气：离线重启从 PCF85063 RTC 恢复时间；联网后 SNTP 自动校时并写回 RTC；天气显示、手动刷新、城市切换持久化与断网/过期标注正确
4. 宠物帧率与节流：轻触/滑动/摇晃流畅，30 秒内多次互动不高频刷写 NVS，关机前状态落盘
5. 关机失败回滚（用 `-DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1` 构建）
6. Wi-Fi 扫描/连接/重连（已连接状态下扫描不丢状态），密码不泄漏到日志
7. 长时间运行：内部 DIRAM 剩余水位（`esp_get_free_internal_heap_size()`）与内存是否泄漏

---

## 8. 本地未入库内容

以下均被 `.gitignore` 排除，克隆后会自动重建，**不属于遗漏**：

- `anyue-pixel-buddy/build/`（约 245 MB，且因陷阱 7 处于不完整状态，可直接删除）
- `anyue-pixel-buddy/build_clean/`、`build_fault/`（临时构建目录）
- `anyue-pixel-buddy/managed_components/`、`sdkconfig`、`.vscode/`
- `ESP32-S3-Touch-AMOLED-2.16/`（Waveshare 官方参考仓库）
- `.workbuddy-ai/`（本地工作记录）

---

## 9. 上手建议

1. 先跑通 `./tests/host/run_tests.sh` 与 `idf.py -B build_clean build`，确认工具链与主机单测正常
2. 读 `AGENTS.md` 的 §5（架构）、§6（素材）、§8（工作流）以及 `GEMINI_HANDOFF_REVIEW.md`
3. 下一阶段按 `feat/market`（复用 `json_util` + `espressif/cjson`）→ `feat/xiaoyue-voice` 顺序推进
4. 每完成一个功能就更新 `README.md`、`HANDOFF.md` 与相关规格文档
