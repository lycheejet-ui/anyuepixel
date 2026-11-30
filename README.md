# ANYUE Pixel Buddy

广州安粤信息科技有限公司品牌桌面伴侣设备固件（ESP32-S3）。

产品定位为**品牌化的实用型桌搭终端**，V1 聚焦四个应用：像素数字宠物、时钟与天气、股票行情、语音助手。四个应用共享同一个角色 **小悦（Xiaoyue）**——她既是桌面上的像素机器人，也是语音助手的人设。不是游戏掌机。

---

## 当前进度

| 阶段 | 内容 | 状态 |
|---|---|---|
| 第一阶段 | 官方 LVGL 9 基线示例验证（显示、触摸链路打通） | 已完成 |
| 第二阶段 | BSP 硬件基线与电源管理：显示/触摸、PMU、RTC、IMU、按键、音频、设置面板 | 已完成 |
| 第三阶段 | 品牌素材接入（小悦形象 + 开关机动画） | 已完成（悦先行开关机动画 + 小悦精灵表与状态机） |
| 第四阶段 | 网络基础：Wi-Fi 连接、SNTP 校时、后端契约与 HTTPS 客户端 | 已完成 |
| 第五阶段 | 四大应用（数字宠物、时钟天气、行情、语音助手） | 数字宠物、时钟与天气及四应用 UI Shell 已完成；行情与语音助手待开发 |

第二阶段已实现：共享 I²C1 总线上的 AXP2101 电源管理、PCF85063 RTC、QMI8658 IMU，ES8311/ES7210 音频通路，GPIO18 按键，以及 NVS 持久化的亮度/音量设置与息屏策略。

第三阶段已完成「悦先行 + 广州安粤」开/关机动画（v2 已替换原 v1 素材）：从 `yuexianxing_anyue_pack_v2` 原始 lockup 位图拆出红弧、「悦」「先」「行」主字形与「广」「州」「安」「粤」公司名字形（A8 掩码 + 薄荷绿高光条，共 63.1 KB），由 `ui_splash.c` 以 LVGL 动画驱动，开机 4.2 s、关机 3.9 s；关机失败可完整回滚。

第四阶段已完成网络基础：`wifi_manager` 提供扫描/连接/断开/忘记与退避自动重连，凭据由 ESP-IDF 写入 NVS 且不打印密码；`time_sync` 支持开机从有效 PCF85063 RTC 恢复系统时间、SNTP 校时并回写硬件 RTC；`api_client` 强制 HTTPS + CA 校验，带超时与退避重试；后端契约见 [`BACKEND_API.md`](BACKEND_API.md)。设置面板已提供可用的 Wi-Fi 配置界面，主界面顶栏显示网络状态。网关地址通过 `CONFIG_ANYUE_API_BASE_URL` 注入，留空即保持离线模式。

第五阶段已落地 **数字宠物（Milestone 6）** 与 **时钟与天气（Milestone 7）**：
- **数字宠物**：`ui_pet.c` + `pet_state.c` 从 `xiaoyue_sheet.bin`（13 组动画 / 49 帧 / 516,096 B）按 7× 最近邻展开至 PSRAM 帧缓冲，支持轻触/滑动/10 Hz 摇晃互动、心情等级与 30 秒节流 NVS 持久化（关机前同步落盘）。
- **时钟与天气及四应用轻量 Shell**：`ui_shell.c` 提供顶部状态栏 + 底部四应用切换栏（「小悦 / 天气 / 行情 / 语音」，行情与语音为深色占位页）；`services/weather_service.c` 基于 `espressif/cjson` 与统一 `json_util.c` 后台异步拉取 `/v1/weather`（30 分钟刷新、90 分钟过期标注、断网与报错保留缓存、NVS 城市持久化）；构建期由 `tools/gen_cjk_fonts.py` 从 Noto Sans SC 生成 LVGL 9 18px（完整 GB2312）与 22px 标题 C 字库（`SIL OFL 1.1`），并预留 `lv_binfont_create()` SPIFFS 扩展字库接口。

> **验证说明**：当前全部代码已完成编译与主机侧单元测试验证，**尚未在物理开发板实机烧录验证**。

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

## 后端与网络配置

后端地址与 NTP 服务器通过 Kconfig 注入，不写在源码里：

```bash
cd anyue-pixel-buddy
idf.py menuconfig      # ANYUE Pixel Buddy → Backend API base URL / SNTP server
```

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `CONFIG_ANYUE_API_BASE_URL` | 空 | 必须以 `https://` 开头；留空则天气/行情/语音保持禁用，本地功能不受影响 |
| `CONFIG_ANYUE_NTP_SERVER` | `pool.ntp.org` | 开机校时使用的 NTP 服务器 |
| `CONFIG_ANYUE_DEFAULT_CITY_ID` | `guangzhou` | 天气接口的默认城市标识 |

设备只访问自建网关，第三方密钥全部留在服务端；接口定义见 [`BACKEND_API.md`](BACKEND_API.md)。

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

- 固件、源码、NVS 默认值与二进制资源中**不得出现**任何 API 密钥、证书或后端凭据；天气、行情与语音服务统一经由自建 HTTPS 后端转发。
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
