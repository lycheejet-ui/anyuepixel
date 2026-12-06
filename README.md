# ANYUE Pixel Buddy（悦先行）

广州安粤信息科技有限公司的桌面智能摆件固件。

- 硬件：**ESP32-S3-Touch-AMOLED-2.16**
- 角色：**笑虾虾**（唯一角色，已全面替换历史名称）
- 四个全屏模块：笑虾虾 / 天气与日历 / 股票行情 / 语音助手
- 当前固件：`v0.1.0-test`（客户测试版）

---

## 快速入口

### 客户 / 产品

- **固件下载**：[v0.1.0-test](https://github.com/lycheejet-ui/anyuepixel/releases/tag/v0.1.0-test)（空 Key 构建）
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
- [API 管理审计](docs/API_MANAGEMENT_AUDIT.md)
- [API 管理交付报告](docs/API_MANAGEMENT_DELIVERY_REPORT.md)
- [完整审查包](CLAUDE_CODE_REVIEW.md)

---

## 产品功能

### 1. 笑虾虾

- 8 种情绪动画：idle / blink / happy / curious / surprised / sleepy / wake-up / low-battery
- 触摸互动：摸头、戳左右脸、双击；星星粒子与轻微位移
- 摇晃检测（QMI8658）
- 早晚状态：6–10 点唤醒、22–6 点困倦
- 天气情绪：晴 / 云 / 阴 / 雨 / 雷 / 雪 映射到现有情绪
- **不支持左右倾斜歪头**（已按产品决定移除）

### 2. 天气与日历

- ShowAPI 实况天气、温度、湿度、AQI
- 48 座城市切换、NVS 缓存、离线标注
- 日历：公历、星期、农历、96 px 大号时钟
- 12/24 小时制设置

### 3. 股票行情

- DataBull A 股行情
- 涨红跌绿（A 股习惯）
- 设置 → 股票代码，输入 6 位 A 股代码（自动识别 SSE/SZSE/BSE）
- 5 分钟刷新、断网保留缓存

### 4. 语音助手

- 按住说话，松开提交；播报中可再次按住打断
- DeepSeek ASR → SSE Chat → 句子级 TTS → ES8311 播放
- 非思考模式（`thinking.type=disabled`）
- 4 轮 RAM 上下文，不落盘
- 屏幕显示回答摘要，不显示用户原话
- 当前语音为普通话；粤语 TTS 发音质量不合格，已隐藏粤语语音切换

### 5. 设置与系统

- Wi-Fi 扫描/连接/自动重连
- 亮度、音量、静音、息屏时间
- 城市、时间制式
- **API 设置**：临时热点 + 手机网页，修改五项服务 Key
- 电源管理、休眠唤醒、低电量状态

---

## 技术栈

| 类别 | 技术 | 版本 |
|---|---|---|
| SoC | ESP32-S3R8 | 8 MB PSRAM |
| Flash | 16 MB | — |
| SDK | ESP-IDF | v6.0.2 |
| GUI | LVGL | 9.x |
| BSP | waveshare/esp32_s3_touch_amoled_2_16 | 2.0.1 |
| 屏幕 | CO5300 AMOLED | 480×480 |
| 音频 | ES8311 + ES7210 | I2S |
| IMU | QMI8658 | I2C |
| RTC | PCF85063 | I2C |
| PMU | AXP2101 | I2C |

---

## 仓库结构

```text
anyuepixel/
├── anyue-pixel-buddy/          # 固件工程（ESP-IDF 项目根）
│   ├── main/
│   │   ├── app_main.c          # 启动顺序
│   │   ├── board/              # 显示/音频/IMU/PMU/RTC/按键
│   │   ├── services/           # 天气/股票/语音/聊天/API 配置/设置
│   │   └── ui/                 # 四页 UI、手势、字体/动画资产
│   ├── tests/host/             # 主机侧单元测试
│   ├── tools/                  # 字体/形象/预览生成脚本
│   └── partitions.csv
├── docs/                       # 开发/架构/API/发布/API 管理文档
├── customer-delivery/          # 客户交付文档
├── release/v0.1.0-test/        # 客户测试版发布包
├── USER_MANUAL.md
├── FIRMWARE_INSTALLATION.md
├── API_MAINTENANCE.md
├── PROJECT_AUDIT.md
├── DELIVERY_REPORT.md
└── CLAUDE_CODE_REVIEW.md       # 单文件源码审查包
```

历史目录 `xiaoyue_pack/`、`logo_anim_pack/`、`yuexianxing_anyue_pack_v2/` 为早期素材归档，固件不再引用；当前角色统一为笑虾虾。

---

## 构建

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
cd anyue-pixel-buddy
idf.py -B build_clean build
```

烧录：

```bash
idf.py -B build_clean -p /dev/cu.usbmodem101 flash
```

### 空 Key 客户构建

```bash
idf.py -B build_public \
  -DSDKCONFIG=build_public/sdkconfig \
  -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.public.defaults" \
  build
```

`CONFIG_ANYUE_PUBLIC_BUILD=y` 会忽略本地 `*_secrets.h`，所有 API Key 默认为空，由客户在设备 API 设置页填写。

---

## 测试

```bash
cd anyue-pixel-buddy
./tests/host/run_tests.sh
```

覆盖：日历、天气、行情、手势、聊天协议、SSE、TTS 重采样、字体覆盖、语音状态机。

---

## API 配置

五项服务独立配置，NVS 双槽 + CRC + 活动指针：

| 服务 | Provider |
|---|---|
| 天气 | ShowAPI |
| 股票 | DataBull |
| ASR | DeepSeek |
| Chat | DeepSeek |
| TTS | DeepSeek |

设备端流程：设置 → API 设置 → 手机连 `ANYUE-Setup-XXXX` → 打开 `192.168.4.1` → 测试并保存。

详见 [API_MAINTENANCE.md](API_MAINTENANCE.md) 与 [docs/API_MANAGEMENT_DELIVERY_REPORT.md](docs/API_MANAGEMENT_DELIVERY_REPORT.md)。

---

## 当前状态

**已实现并编译通过**

- 四页 UI、笑虾虾互动、天气/日历、股票、语音链路
- API 运行期配置入口、NVS 双槽、五项连接测试
- 空 Key 公开构建、客户测试版 Release

**已实现但未实机验证**

- API 配置热点、手机网页、五项测试、重启保持

**已知限制**

- ASR 为整文件上传，约 3–4 秒
- TTS 为 HTTP 流式，不是 WebSocket
- 粤语 TTS 发音不合格
- NVS 未加密，配置页为本地 HTTP
- 无 Provider Adapter，仅支持现有协议

详细缺口见 [DELIVERY_REPORT.md](DELIVERY_REPORT.md)。

---

## 安全

- 真实 API Key 不进入 Git，不写入日志
- 公开固件使用空 Key 构建
- 本地开发使用 `*_secrets.h`，已被 `.gitignore` 排除
- 客户 Key 通过设备 API 设置页写入 NVS

---

## 许可证与素材

- 笑虾虾角色素材来源与授权见 `AGENTS.md` 与 `PRODUCT_SPEC.md`
- 第三方组件许可证见 `anyue-pixel-buddy/managed_components/`
- 字体使用 Noto Sans SC / OFL，见 `main/ui/assets/OFL.txt`
