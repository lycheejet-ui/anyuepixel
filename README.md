# ANYUE Pixel Buddy

广州安粤信息科技有限公司品牌桌面伴侣设备固件（ESP32-S3）。

产品定位为**品牌化的实用型桌搭终端**，V1 聚焦四个应用：像素数字宠物、时钟与天气、股票行情、语音助手。四个应用共享同一个角色 **小悦（Xiaoyue）**——她既是桌面上的像素机器人，也是语音助手的人设。不是游戏掌机。

---

## 交付入口

**硬件：ESP32-S3-Touch-AMOLED-2.16（8 MB PSRAM / 16 MB Flash）。**

### 客户 / 产品

- **固件下载：[v0.1.0-test 客户测试版](https://github.com/lycheejet-ui/anyuepixel/releases/tag/v0.1.0-test)**（空 Key，需在设备 API 设置中填写）

- [用户手册](USER_MANUAL.md)
- [硬件采购与烧录](FIRMWARE_INSTALLATION.md)
- [API 配置与维护](API_MAINTENANCE.md)
- [客户交付包](customer-delivery/)

### 开发

- [项目审计](PROJECT_AUDIT.md)
- [开发文档](docs/DEVELOPMENT.md)
- [系统架构](docs/ARCHITECTURE.md)
- [API 参考](docs/API_REFERENCE.md)
- [发布流程](docs/RELEASE_PROCESS.md)

### 当前交付状态

- 固件可构建、可运行；
- 设备端 API 配置已实现（AP + 手机网页 + NVS 双槽），**待安粤实机验证**；
- 公开固件前必须使用空 Key 构建，避免密钥泄露；
- 详见 [DELIVERY_REPORT.md](DELIVERY_REPORT.md)。

---

## 当前进度

| 阶段 | 内容 | 状态 |
|---|---|---|
| 第一阶段 | 官方 LVGL 9 基线示例验证（显示、触摸链路打通） | 已完成 |
| 第二阶段 | BSP 硬件基线与电源管理：显示/触摸、PMU、RTC、IMU、按键、音频、设置面板 | 已完成 |
| 第三阶段 | 品牌素材接入（小悦形象 + 开关机动画） | 已完成（悦先行开关机动画 + 小悦精灵表与状态机） |
| 第四阶段 | 网络基础：Wi-Fi 连接、SNTP 校时、后端契约与 HTTPS 客户端 | 已完成 |
| 第五阶段 | 四大应用（数字宠物、时钟天气、行情、语音助手） | 数字宠物、ShowAPI 直连天气与日历、DataBull A 股直连行情已实机打通；语音助手 V1 文字对话已接入（待实机验证） |

第二阶段已实现：共享 I²C1 总线上的 AXP2101 电源管理、PCF85063 RTC、QMI8658 IMU，ES8311/ES7210 音频通路，GPIO18 按键，以及 NVS 持久化的亮度/音量设置与息屏策略。

第三阶段已完成「悦先行 + 广州安粤」开/关机动画（v2 已替换原 v1 素材）：从 `yuexianxing_anyue_pack_v2` 原始 lockup 位图拆出红弧、「悦」「先」「行」主字形与「广」「州」「安」「粤」公司名字形（A8 掩码 + 薄荷绿高光条，共 63.1 KB），由 `ui_splash.c` 以 LVGL 动画驱动，开机 4.2 s、关机 3.9 s；关机失败可完整回滚。

第四阶段已完成网络基础：`wifi_manager` 提供扫描/连接/断开/忘记与退避自动重连，凭据由 ESP-IDF 写入 NVS 且不打印密码；`time_sync` 支持开机从有效 PCF85063 RTC 恢复系统时间、SNTP 校时并回写硬件 RTC；ShowAPI 与 DataBull 直连 HTTPS 客户端均强制启用 ESP-IDF CA Bundle 证书链验证与主机名校验。

第五阶段当前成果：
- **数字宠物（小夏夏）**：支持触控、倾斜、低电/充电等多状态动态交互与 NVS 状态持久化。
- **天气与日历（ShowAPI 3540-1 直连 HTTPS）**：`weather_cities.c` 内置 48 座重点城市定位选城，直接解析 `weather`、`temperature`、`humidity` 与 `now.air_quality.pm2_5`（取整显示 `PM2.5`），支持 NVS 缓存恢复与双指切换日历/天气视图（主机 32 项单元测试通过，实机联网验证通过）。
- **股票行情 MVP（DataBull `/cn/stock/tick` 直连 HTTPS）**：第一阶段默认展示上证指数（`000001`，`tick_type=index`），由固件精准计算涨跌额与涨跌幅（2 位小数），严格采用 A 股红涨绿跌配色、12 种状态模型、前台 5 分钟刷新调度与并发去重，支持 NVS 缓存与断网/错误保留机制；`sdkconfig.defaults` 已启用 TLS 1.3 与交叉签名证书验证（主机 23 项以上单元测试通过，实机联网验证通过）。
- **语音助手**：V1 文字对话已接入 DeepSeek Chat Completions（`deepseek-flash`，非思考模式，`safety_check=high`，JSON 结构由系统提示词约束），支持 4 轮 RAM 上下文与屏幕短摘要；ASR、TTS 与麦克风交互留待 V2/V3。

## 硬件平台

**Waveshare ESP32-S3-Touch-AMOLED-2.16**

- SoC：ESP32-S3R8，双核 Xtensa LX7 @ 240 MHz，8 MB PSRAM，16 MB NOR Flash
- 显示：2.16 英寸 480×480 QSPI AMOLED（CO5300）
- 触摸：CST9220（共享 I²C，SCL=GPIO14 / SDA=GPIO15）
- 传感器：QMI8658 六轴 IMU、PCF85063ATL RTC
- 电源：AXP2101 PMU
- 音频：ES8311 编解码器 + ES7210 双麦 ADC
- 无线：2.4 GHz Wi-Fi 802.11 b/g/n、Bluetooth 5 LE

完整引脚映射与硬件约束见 [`AGENTS.md`](AGENTS.md)。

## 品牌素材

### `xiaoyue_pack/` — 小悦像素形象

48×48 逻辑像素，设备上按整数 10× 放大到 480×480。

- `frames_native_48/`、`frames_x10_480/` 原始帧与预放大帧（各 49 帧）
- `spritesheet_native_48.png` + `spritesheet.json` 精灵表（8 列 × 7 行）与动画时序
- `gif/`、`scenes/` 动画预览与场景背景
- `xiaoyue_generate.py` 生成脚本

内置 **13 组动画 / 49 帧**：`idle`、`blink`、`walk`、`scan`、`happy`、`curious`、`surprised`、`sleepy`、`wake-up`、`low-battery`、`found`、`route`、`done`。全部由生成脚本产出，未手工补帧。

### `yuexianxing_anyue_pack_v2/` — 「悦先行 + 广州安粤」开关机动画（当前启用）

480×480 @ 25 fps，白底（light）与深色（dark）两版。v2 在 v1 基础上新增公司名「广州安粤」与薄荷绿高光 `#7CFFD6`。

- 开机 `boot_*`：4.2 s / 105 帧
- 关机 `shutdown_*`：3.9 s / 97 帧
- 逐帧 PNG 序列、MP4/GIF 预览、静态定格图、透明分层 lockup（`lockup_dark_transparent_480.png`）
- `logo_anim.py` 生成脚本

两个动画均以纯黑起始、纯黑收尾，与屏幕点亮/熄灭衔接。

> **实现方案**：采用 **LVGL 程序化 A8 掩码方案**（[`ui_splash.c`](anyue-pixel-buddy/main/ui/ui_splash.c) + [`gen_brand_assets.py`](anyue-pixel-buddy/tools/gen_brand_assets.py)），拆分为 8 个元素 A8 掩码 + 高光条（共 `64,585 B` / `63.1 KB` Flash，0 RAM 增量），兼顾 100% 原始字形/版式还原与轻量存储。（`logo_anim_pack/` 仅作 v1 历史归档保留，固件不再引用。）

## 仓库结构

```
anyuepixel/
├── AGENTS.md                  # 工程规则：产品范围、引脚映射、架构、素材与安全约束
├── PRODUCT_SPEC.md            # V1 产品规格
├── REUSE_AUDIT.md             # 官方仓库源码资产复用与许可证审计
├── BACKEND_API.md             # 后端 API 契约（网关实现方对接用）
├── GEMINI_HANDOFF_REVIEW.md   # 代码接手审查与工程健康核查报告
├── xiaoyue_pack/              # ★ 小悦像素形象与动画素材
├── yuexianxing_anyue_pack_v2/ # ★ 「悦先行 + 广州安粤」开关机动画素材（当前启用）
├── logo_anim_pack/            # 早期 v1 开关机动画素材（历史归档，固件不再使用）
├── anyue-pixel-buddy/         # ★ 产品固件工程（ESP-IDF 项目根）
│   ├── main/
│   │   ├── app_main.c         # 启动流程编排
│   │   ├── board/             # 板级驱动：display / audio / imu / keys / pmu / rtc
│   │   ├── services/          # 服务层：电源、设置、Wi-Fi、SNTP/RTC、HTTPS、JSON、天气、宠物状态
│   │   ├── ui/                # LVGL 界面：四应用 Shell、宠物、时钟天气、设置/Wi-Fi/诊断、品牌动画、CJK 字体
│   │   └── Kconfig.projbuild  # 后端地址、NTP 服务器、默认城市
│   ├── components/XPowersLib/ # AXP2101 驱动（MIT）
│   ├── tools/                 # 品牌/宠物/CJK 字体生成脚本
│   ├── tests/host/            # 主机侧纯 C 单元测试（run_tests.sh）
│   ├── partitions.csv         # 分区表（8 MB factory + 7 MB SPIFFS）
│   ├── sdkconfig.defaults     # 构建基线配置
│   └── dependencies.lock      # 组件版本锁定
└── main/                      # 早期空桩工程（历史遗留，非产品代码）
```

> `anyue-pixel-buddy/` 才是产品固件工程。根目录的 `CMakeLists.txt` 与 `main/anyuepixel.c` 是最初创建的空壳，保留仅为兼容历史操作习惯，构建时请进入 `anyue-pixel-buddy/`。

## 开发环境

- **ESP-IDF v6.0.2**（基线版本，请勿使用 6.1.x）
- 目标芯片：`esp32s3`
- LVGL 9（由板级 BSP 解析版本，勿独立覆盖）
- 板级组件：`waveshare/esp32_s3_touch_amoled_2_16 ^2.0.1`

## 构建与烧录

```bash
cd anyue-pixel-buddy

# 首次初始化
idf.py set-target esp32s3

# 构建（或独立洁净目录构建）
idf.py build
idf.py -B build_clean build

# 主机侧纯 C 单元测试（无需硬件）
./tests/host/run_tests.sh

# 烧录并监视串口（端口以 ls /dev/cu.* 实际结果为准）
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

`sdkconfig` 与 `managed_components/` 为本地生成内容，不纳入版本管理；克隆后首次构建会自动依据 `sdkconfig.defaults` 与 `dependencies.lock` 还原。

## 天气与股票 API 配置及后续替换指南

当前样机阶段采用**设备直连 HTTPS API**，本地密钥文件均通过 `.gitignore` 严格忽略，**不会提交到 GitHub**。最终成品交付或量产时，可按以下三种场景升级或替换 API。

### 1. 当前样机直连模式：填写/更换 API 密钥与默认参数

#### 天气模块（ShowAPI 国际版 3540-1）

1. 复制模板文件为本地密钥文件：
   - 模板：`anyue-pixel-buddy/main/services/showapi_secrets.example.h`
   - 本地密钥：`anyue-pixel-buddy/main/services/showapi_secrets.h`（已被 `.gitignore` 忽略）
2. 填入控制台获取的 `AppKey`：
   ```c
   #define SHOWAPI_APP_KEY "你的ShowAPI_AppKey"
   ```
3. 如需调整天气接口基址或默认城市，修改 [`showapi_config.h`](anyue-pixel-buddy/main/services/showapi_config.h) 与 [`weather_cities.c`](anyue-pixel-buddy/main/services/weather_cities.c)（若 `showapi_secrets.h` 不存在或留空，固件仍可编译并在屏幕提示未配置）。

#### 股票模块（DataBull 实时 Tick）

1. 复制模板文件为本地密钥文件：
   - 模板：`anyue-pixel-buddy/main/services/databull_secrets.example.h`
   - 本地密钥：`anyue-pixel-buddy/main/services/databull_secrets.h`（已被 `.gitignore` 忽略）
2. 填入 DataBull 控制台生成的 `API Token`（固件通过 `Authorization: Bearer <token>` Header 发送，绝不放进 URL 或日志）：
   ```c
   #define DATABULL_API_TOKEN "你的DataBull_Token"
   ```
3. 默认标的与刷新周期集中定义在 [`databull_config.h`](anyue-pixel-buddy/main/services/databull_config.h)：
   - `DATABULL_ENDPOINT_BASE`：`https://api.databull.cn/cn/stock/tick`
   - `DATABULL_DEFAULT_SYMBOL`：`000001`（注意必须是 4–8 位裸代码，不带 `SSE:`）
   - `DATABULL_DEFAULT_TICK_TYPE`：`index`
   - `DATABULL_DEFAULT_DISPLAY_NAME`：`上证指数`
   - `MARKET_REFRESH_INTERVAL_MS`：`300000U`（前台 5 分钟刷新间隔，禁止散落硬编码）
4. **TLS 1.3 说明**：`api.databull.cn` 强制要求 TLS 1.3 且使用交叉签名证书链，已在 [`sdkconfig.defaults`](anyue-pixel-buddy/sdkconfig.defaults) 中默认开启 `CONFIG_MBEDTLS_SSL_PROTO_TLS1_3=y` 与 `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y`（同时保留 TLS 1.2，兼容 ShowAPI）。

### 2. 最终成品替换新 API 服务商（代码修改清单）

#### 替换天气 API（保留 `ui_weather_calendar.c` 页面与城市选择器）

1. **配置与密钥**：新增或更新 `main/services/*_secrets.example.h`、`*_secrets.h`（同步写入 `.gitignore`）及 `*_config.h`。
2. **HTTPS 传输层**：替换 [`showapi_http.h`](anyue-pixel-buddy/main/services/showapi_http.h) / [`showapi_http.c`](anyue-pixel-buddy/main/services/showapi_http.c)（如改文件名需同步更新 [`main/CMakeLists.txt`](anyue-pixel-buddy/main/CMakeLists.txt) 与 [`run_tests.sh`](anyue-pixel-buddy/tests/host/run_tests.sh)），务必保留 `esp_crt_bundle_attach` 证书验证与密钥脱敏。
3. **JSON 解析与 NVS 缓存**：修改 [`weather_logic.c`](anyue-pixel-buddy/main/services/weather_logic.c) 的解析函数，将新接口字段映射填充至 `showapi_weather_data_t`（`weather_text`、`temp_c_display`、`humidity_pct`、`pm25_display`）；若缓存字段结构变化，请同步递增 NVS 缓存版本号。
4. **后台调度接线**：更新 [`weather_service.c`](anyue-pixel-buddy/main/services/weather_service.c) 中的请求与解析调用。
5. **回归测试与编译**：同步更新 `tests/host/test_showapi_weather.c` 与 `test_weather_calendar_stage3.c`，运行主机单测及 `idf.py -B build_clean build`。

#### 替换股票 API（保留 `ui_market.c` 三层界面与 5 分钟调度器）

1. **配置与密钥**：替换 [`databull_config.h`](anyue-pixel-buddy/main/services/databull_config.h) 与 `databull_secrets*.h`（新密钥文件须加入 `.gitignore`）。
2. **HTTPS 传输层**：替换 [`databull_http.h`](anyue-pixel-buddy/main/services/databull_http.h) / [`databull_http.c`](anyue-pixel-buddy/main/services/databull_http.c)（如改文件名同步更新 `main/CMakeLists.txt` 与 `run_tests.sh`）。
3. **JSON 解析与计算**：修改 [`market_logic.c`](anyue-pixel-buddy/main/services/market_logic.c) 中的 `market_parse_databull_tick_json()`；只要最终向 `market_quote_t` 填入 `last_price`、`last_close`、`change_amount`、`change_percent`，A 股红涨绿跌颜色逻辑、12 状态机、5 分钟前台调度器与 `ui_market.c` 均无需大改。若缓存结构体变更，请递增 `MARKET_NVS_CACHE_VERSION`。
4. **后台调度接线**：更新 [`market_service.c`](anyue-pixel-buddy/main/services/market_service.c) 中的 `perform_tick_fetch()`。
5. **回归测试与编译**：同步更新 [`test_market_stage4.c`](anyue-pixel-buddy/tests/host/test_market_stage4.c)，运行主机单测及 `idf.py -B build_clean build`。

### 3. 量产阶段迁移至自建中转后端（推荐）

批量出货时，不建议将商业 API Key/Token 直接编入设备固件；可将第三方密钥收敛至自有 HTTPS 网关（参考 [`BACKEND_API.md`](BACKEND_API.md)），设备端只需：
- 将 `*_config.h` 中的请求域名改为自建网关（或通过 `idf.py menuconfig` 中的 `CONFIG_ANYUE_API_BASE_URL` / `CONFIG_ANYUE_NTP_SERVER` 注入）；
- 设备端鉴权改为设备凭证/只读签名；
- 调整 `*_http.c` 与 `*_logic.c` 对应的解析字段并更新 NVS 缓存版本号。

### 4. 提交代码前密钥防泄漏核查命令

```bash
git status --short
git check-ignore -v anyue-pixel-buddy/main/services/showapi_secrets.h anyue-pixel-buddy/main/services/databull_secrets.h
```

必须确认两份 `*_secrets.h` 均命中 `.gitignore`，且未出现在 `git status` 的待提交列表中。

## 语音助手 V1 — DeepSeek 文字对话

V1 仅打通「文字 → DeepSeek → 屏幕摘要」链路，**不启用麦克风、ASR、TTS 与音频播放**。语音页在 V1 下不显示「按住说话」，改为文字测试提示；V2/V3 沿用同一套 Chat Service。

### 配置

```bash
cp anyue-pixel-buddy/main/services/deepseek_secrets.example.h \
   anyue-pixel-buddy/main/services/deepseek_secrets.h
# 编辑 deepseek_secrets.h，填入 DEEPSEEK_API_KEY
```

`deepseek_secrets.h` 已被 `.gitignore` 忽略。未配置时固件仍可编译，界面显示 `未配置`，不会伪造回答。

### 开发调试（仅工程验证）

默认 `CONFIG_ANYUE_CHAT_DEV_CONSOLE=y`，UART0 提供：

| 命令 | 作用 |
|---|---|
| `chat.send <文本>` | 走正式 Chat Service 提交一次对话 |
| `chat.clear` | 清空 RAM 中的 4 轮上下文 |
| `chat.state` | 打印状态、上下文轮数与 token 计数 |

量产固件必须关闭 `CONFIG_ANYUE_CHAT_DEV_CONSOLE`。

### 模块边界

| 文件 | 职责 |
|---|---|
| `chat_config.h/.c` | 端点、模型、限额、系统提示词 |
| `chat_protocol.c` | 请求组装、响应解析、HTTP 映射、UTF-8 截断（纯 C，可主机测试） |
| `deepseek_client.c` | HTTPS 传输（CA Bundle、45 s 超时、一次有界重试） |
| `chat_service.c` | 后台任务、4 轮 RAM 上下文、状态机、快照 |
| `assistant_ui_adapter.c` | 把对话状态映射到既有语音页与头像状态 |
| `chat_console.c` | 开发串口命令 |

### 已知限制

1. 密钥编入固件，物理提取 Flash 可还原，仅适用于小批量样机；量产须迁移到自建网关。
2. 上下文仅存 RAM，重启即清空，不写 NVS/Flash。
3. 非流式响应，单次请求上限 8 KB、响应上限 32 KB。
4. DeepSeek 的 `safety_check` 不替代运营方自身的内容审核与 AI 服务合规义务。
5. 官方 API 不允许 `response_format=json_object` 与 `safety_check` 同时出现；V1 固定 `safety_check=high` + `response_format=text`，JSON 结构由系统提示词约束，解析失败时报 `回答格式异常` 而不展示原文。

## 参考仓库

板级驱动与示例来自 Waveshare 官方开源仓库，本地以**独立检出**方式保留，不纳入本仓库：

```bash
git clone https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.16.git
cd ESP32-S3-Touch-AMOLED-2.16 && git checkout e8e5d13
```

审计基准提交：`e8e5d13`（`main` 分支）。该仓库仅作驱动与初始化范式参考，不作为产品代码修改对象。

## 第三方依赖与许可证

| 组件 | 版本 | 许可证 |
|---|---|---|
| Waveshare `esp32_s3_touch_amoled_2_16` | 2.0.1 | Apache-2.0 |
| Waveshare `esp_lcd_touch_cst9217` | 2.0.0 | Apache-2.0 |
| Waveshare `qmi8658` | 2.0.2 | Apache-2.0 |
| LVGL | 9.6.0 | MIT |
| `espressif/esp_lvgl_adapter` | 0.6.4 | Apache-2.0 |
| `espressif/cjson` | 1.7.19~2 | MIT |
| `esp_lcd_co5300` / `esp_lcd_touch` / `esp_codec_dev` | 2.2.0 / 1.2.1 / 1.5.11 | Apache-2.0 |
| XPowersLib | 本地随附 | MIT |
| Noto Sans SC（子集字体资产） | — | SIL OFL 1.1（[`OFL.txt`](anyue-pixel-buddy/main/ui/assets/fonts/OFL.txt)） |

详见 [`REUSE_AUDIT.md`](REUSE_AUDIT.md)。

## 安全与合规约束

- 公开源码、示例模板（`*_secrets.example.h`）、Git 历史与设备日志中**严禁出现**任何真实 API Key/Token；样机阶段直连凭据仅保存在已被 `.gitignore` 忽略的本地 `*_secrets.h` 文件中，量产阶段须迁移至自建 HTTPS 后端托管密钥。
- 行情数据须来自许可允许展示的数据源，延迟数据必须标注为延迟并显示报价时间戳。
- 语音助手仅允许白名单动作（待办/提醒/笔记的增删查），破坏性操作与歧义时间需二次确认。
- 默认不记录原始语音与笔记内容。

## 文档索引

- [`HANDOFF.md`](HANDOFF.md) — **交接说明**：当前进度、代码地图、已知陷阱、下一步
- [`GEMINI_HANDOFF_REVIEW.md`](GEMINI_HANDOFF_REVIEW.md) — **代码接手审查**：构建实测、技术债、文档差异与模块状态
- [`AGENTS.md`](AGENTS.md) — 工程规则、引脚约束与素材规范（实现前必读）
- [`PRODUCT_SPEC.md`](PRODUCT_SPEC.md) — V1 产品规格
- [`REUSE_AUDIT.md`](REUSE_AUDIT.md) — 源码资产复用与许可证审计
- [`BACKEND_API.md`](BACKEND_API.md) — 后端 API 契约（网关实现方对接用）
- [`xiaoyue_pack/README.md`](xiaoyue_pack/README.md) — 小悦形象包说明
- [`yuexianxing_anyue_pack_v2/README.md`](yuexianxing_anyue_pack_v2/README.md) — 开关机动画包（v2 当前启用）说明

---

© 广州安粤信息科技有限公司
