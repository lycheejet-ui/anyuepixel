# ANYUE Pixel Buddy

广州安粤信息科技有限公司品牌桌面伴侣设备固件（ESP32-S3）。

产品定位为**品牌化的实用型桌搭终端**，V1 聚焦四个应用：像素数字宠物「安小巡」、时钟与天气、股票行情、语音助手「小跃」。不是游戏掌机。

---

## 当前进度

| 阶段 | 内容 | 状态 |
|---|---|---|
| 第一阶段 | 官方 LVGL 9 基线示例验证（显示、触摸链路打通） | 已完成 |
| 第二阶段 | BSP 硬件基线与电源管理：显示/触摸、PMU、RTC、IMU、按键、音频、设置面板 | 已完成 |
| 第三阶段 | 四大应用（数字宠物、时钟天气、行情、语音助手） | 待开发 |

第二阶段已实现：共享 I²C1 总线上的 AXP2101 电源管理、PCF85063 RTC、QMI8658 IMU，ES8311/ES7210 音频通路，GPIO18 按键，以及 NVS 持久化的亮度/音量设置与息屏策略。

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

## 仓库结构

```
anyuepixel/
├── AGENTS.md                  # 工程规则：产品范围、引脚映射、架构与安全约束
├── PRODUCT_SPEC.md            # V1 产品规格
├── REUSE_AUDIT.md             # 官方仓库源码资产复用与许可证审计
├── anyue-pixel-buddy/         # ★ 产品固件工程（ESP-IDF 项目根）
│   ├── main/
│   │   ├── app_main.c         # 启动流程编排
│   │   ├── board/             # 板级驱动：display / audio / imu / keys / pmu / rtc
│   │   ├── services/          # 服务层：电源管理、设置持久化
│   │   └── ui/                # LVGL 界面：硬件基线仪表盘、系统设置面板
│   ├── components/XPowersLib/ # AXP2101 驱动（MIT）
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

# 构建
idf.py build

# 烧录并监视串口（端口以 ls /dev/cu.* 实际结果为准）
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

`sdkconfig` 与 `managed_components/` 为本地生成内容，不纳入版本管理；克隆后首次构建会自动依据 `sdkconfig.defaults` 与 `dependencies.lock` 还原。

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
| LVGL | 9.6.0 | MIT |
| `esp_lvgl_adapter` / `esp_lcd_co5300` / `esp_lcd_touch` / `esp_codec_dev` | — | Apache-2.0 |
| XPowersLib | 本地随附 | MIT |

详见 [`REUSE_AUDIT.md`](REUSE_AUDIT.md)。

## 安全与合规约束

- 固件、源码、NVS 默认值与二进制资源中**不得出现**任何 API 密钥、证书或后端凭据；天气、行情与语音服务统一经由自建 HTTPS 后端转发。
- 行情数据须来自许可允许展示的数据源，延迟数据必须标注为延迟并显示报价时间戳。
- 语音助手仅允许白名单动作（待办/提醒/笔记的增删查），破坏性操作与歧义时间需二次确认。
- 默认不记录原始语音与笔记内容。

## 文档索引

- [`AGENTS.md`](AGENTS.md) — 工程规则与引脚约束（实现前必读）
- [`PRODUCT_SPEC.md`](PRODUCT_SPEC.md) — V1 产品规格
- [`REUSE_AUDIT.md`](REUSE_AUDIT.md) — 源码资产复用与许可证审计

---

© 广州安粤信息科技有限公司
