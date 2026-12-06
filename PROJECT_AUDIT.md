# ANYUE Pixel Buddy 项目审计（PROJECT_AUDIT）

审计日期：2026-12-06  
审计对象：`anyue-pixel-buddy/`（Git 仓库 `lycheejet-ui/anyuepixel`）

## 1. 结论摘要

| 项目 | 实际情况 |
|---|---|
| 芯片目标 | **ESP32-S3**（`CONFIG_IDF_TARGET="esp32s3"`，chip id `0x0009`） |
| 模组 | ESP32-S3R8，8 MB PSRAM |
| Flash | 16 MB（`CONFIG_ESPTOOLPY_FLASHSIZE_16MB`） |
| 开发板 BSP | `waveshare/esp32_s3_touch_amoled_2_16` v2.0.1 |
| 屏幕 | 2.16 英寸 480×480 AMOLED，CO5300 |
| 触摸 | BSP 触摸控制器（I2C） |
| 音频 | ES8311 扬声器 Codec + ES7210 双麦 ADC，共享 I2S |
| IMU | QMI8658 |
| ESP-IDF | v6.0.2 |
| LVGL | 9.x（组件约束 `>=8.3,<10`，实际 9.6） |

> **重要冲突**：本次任务书写的是“ESP32-C6 Touch AMOLED 2.16”，但仓库、BSP、sdkconfig 与构建日志全部是 **ESP32-S3**。C6 与 S3 的 PSRAM、USB、I2S、GPIO 均不同，现有固件**不能**烧到 C6 板。  
> 在客户确认硬件型号前，所有采购/烧录文档均按 ESP32-S3 编写，并明确标注此冲突。

## 2. 已实现功能

- 四页全屏导航：笑虾虾 / 天气与日历 / 股票 / 语音助手。
- 笑虾虾动画：8 种情绪、帧动画、等级、气泡。
- 触摸互动：摸头、戳脸、双击、星星特效；已移除左右倾斜歪头；保留摇晃检测。
- 日历：公历、农历、星期、96 px 时钟、12/24 小时制设置。
- 天气：ShowAPI 实况、AQI、城市切换、离线缓存。
- 股票：DataBull 行情、涨跌配色、自选代码。
- 语音：按住说话 → DeepSeek ASR → SSE Chat → 句子级 TTS → ES8311 播放；支持打断、页面离开取消。
- 设置：亮度、音量、静音、息屏、城市、时间制式、Wi-Fi。
- 电源：PMU、休眠、唤醒、低电量状态。

## 3. API 现状

| 服务 | Provider | Endpoint | 认证 | 配置位置 |
|---|---|---|---|---|
| 天气 | ShowAPI | `https://route.showapi.com/3540-1` | `appKey` 查询参数 | `showapi_secrets.h` |
| 股票 | DataBull | `https://api.databull.cn/cn/stock/tick` | Bearer Token | `databull_secrets.h` |
| ASR | DeepSeek | `https://api.deepseek.com/v1/tools/asr` | Bearer | `deepseek_secrets.h` |
| Chat | DeepSeek | `https://api.deepseek.com/chat/completions` | Bearer | `deepseek_secrets.h` |
| TTS | DeepSeek | `https://api.deepseek.com/v1/tools/tts` | Bearer | `deepseek_secrets.h` |

- 密钥头文件未被 Git 跟踪（`git ls-files` 无 `*_secrets.h`），但**编译时会嵌入固件**。
- 没有运行期 API 配置：换 Key 必须改头文件、重编译、重烧录。
- 没有 Provider Adapter：Endpoint、模型、鉴权均硬编码在各自 client。
- 没有配置测试、回滚、Web 配置页、AP 配置热点。

## 4. 主要缺口

1. **API 自主维护能力未实现**（本次核心需求）。
2. **硬件型号冲突未解决**：C6 vs S3。
3. **公开固件存在密钥泄露风险**：当前构建会把真实 Key 编进 bin。
4. 无 NVS 加密 / Flash 加密 / Secure Boot。
5. 无正式 Release 包、合并固件、manifest、烧录脚本。
6. 无客户交付文档（本次补齐部分）。
7. 语音 ASR 上传仍是最大时延（约 3–4 s / 150–210 KB）。
8. 粤语 TTS 实测为普通话发音，已隐藏语言切换。

## 5. 交付判断

当前状态**不具备**“客户自行采购 C6 硬件并烧录”的条件，原因：

- 固件目标芯片是 S3；
- 没有 API 配置界面，客户无法自行换 Key；
- 公开固件会带真实密钥。

在上述三项解决前，只能作为工程样机交付，不能作为正式量产交付包。
