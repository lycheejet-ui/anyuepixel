# 交接说明（HANDOFF）

> 给接手的开发者 / AI：先读本文件，再读 `AGENTS.md`（工程规则）与 `PRODUCT_SPEC.md`（产品规格）。
> 最后更新：2026-11-29，提交 `c4cc3cf`。

---

## 1. 一句话状态

硬件基线、品牌开关机动画、网络基础层、数字宠物**已完成并编译通过**；四大应用中还剩**时钟天气、行情、语音助手**未做。
所有代码已推送，工作区干净。**尚未在任何真机上烧录验证**。

---

## 2. 构建环境

```bash
# ESP-IDF v6.0.2 已安装，但不在 PATH，必须用 EIM 激活脚本
source ~/.espressif/tools/activate_idf_v6.0.2.sh

cd anyue-pixel-buddy
idf.py build                      # 增量构建
idf.py -B build_clean build       # 全新构建（见下方陷阱 7）
```

- 目标芯片：ESP32-S3，16 MB Flash / 8 MB PSRAM
- 分区：`factory` 8 MB、`storage` SPIFFS 7 MB、`nvs` **仅 24 KB**
- 当前固件 **1,963,856 B**，分区占用 23%；**DIRAM 73.04%，仅剩约 92 KB** —— 新增功能要注意内部 RAM

---

## 3. 代码地图

```
anyue-pixel-buddy/main/
├── app_main.c              启动编排：NVS → 设置 → 显示 → 外设 → 电源 → 宠物 → 网络 → UI
├── Kconfig.projbuild       后端地址 / NTP / 默认城市
├── board/                  板级驱动（display / audio / imu / keys / pmu / rtc）
├── services/
│   ├── power_manager.c     电源状态机、息屏、关机与失败回滚、电量与续航估算
│   ├── settings_store.c    NVS：亮度 / 音量 / 静音 / 息屏超时
│   ├── wifi_manager.c      STA 状态机、扫描、连接、退避重连（worker 任务）
│   ├── time_sync.c         SNTP 校时 + 回写 PCF85063 RTC
│   ├── api_client.c        HTTPS 客户端（强制 https、CA 校验、退避重试）
│   ├── api_contract.h      后端接口路径与设备侧数据结构
│   └── pet_state.c         宠物状态机、心情/等级、批量 NVS 持久化
└── ui/
    ├── ui_hw_baseline.c    顶栏 + 宠物视图 + 诊断面板（原硬件仪表盘已迁入此处）
    ├── ui_pet.c            宠物渲染（帧缓冲合成）、触摸手势、IMU 摇晃
    ├── ui_settings.c       设置面板（亮度/音量/超时/电量/息屏/关机/Wi-Fi/诊断）
    ├── ui_wifi.c           Wi-Fi 扫描列表与密码键盘
    ├── ui_splash.c         品牌开关机动画
    └── assets/             生成的图像资源（勿手工改）
```

素材生成脚本：`tools/gen_brand_assets.py`（品牌字形）、`tools/gen_pet_assets.py`（宠物精灵表）。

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

`main` 当前为 `c4cc3cf`。

---

## 5. 未完成

### 5.1 时钟天气（建议先做，前置条件已齐）
- 前置：`time_sync`（SNTP + RTC）、`api_client`、`BACKEND_API.md` 的 `/v1/weather` 契约
- 待做：JSON 解析（建议引入 `json` 组件用 cJSON）、天气页面 UI、30 分钟缓存与「数据过期」标记
- 注意：`CONFIG_ANYUE_DEFAULT_CITY_ID` 已定义，但还没有代码消费它

### 5.2 股票行情
- 契约：`/v1/market/quote`、`/v1/market/lookup`
- 金额为 ×1000 定点整数，**不要用浮点**
- `delayed=true` 必须在界面标注

### 5.3 语音助手「小悦」
- 契约：`POST /v1/assistant/turn`（`audio/wav` 裸音频）
- **缺口**：`api_client` 目前只支持 JSON POST，需要扩展成支持原始二进制上传
- 动作白名单与二次确认逻辑见 `BACKEND_API.md` §2.4

### 5.4 收尾项
- 宠物 `found` / `route` / `done` 三组动画已接入数据结构但**无触发场景**，应留给待办/提醒联动
- 宠物等级与心情目前只在宠物页显示，未与其他模块联动
- 中文字库未启用，界面文案为英文（Montserrat 无 CJK 字形）。若要中文 UI，需先接入 CJK 字体子集

---

## 6. 已知陷阱（都踩过，务必先看）

1. **不要给 `main` 组件加 `REQUIRES`**。ESP-IDF 对 `main` 的默认行为是「依赖全部组件」，一旦显式写 `REQUIRES` 就会覆盖该行为，导致 `XPowersLib.h` 等找不到。需要新依赖时直接 include，靠默认规则即可。

2. **`.gitignore` 的 `*.bin` 会忽略素材**。已为 `anyue-pixel-buddy/main/ui/assets/*.bin` 加白名单；新增素材目录时要照做。

3. **LVGL 9 的动画会被顶掉**：`lv_anim_start` 会移除「同对象 + 同 `exec_cb`」的既有动画（`lv_anim.c: remove_concurrent_anims`），与时间区间无关。同一属性要做「先淡入后淡出」，必须在淡入完成回调里链式启动。

4. **全屏 `opa_layered` 会申请约 460 KB 图层缓冲**。淡入淡出请用逐对象 `image_opa` + 背景 `bg_opa`/`bg_color`。

5. **不要用 `lv_image_set_scale` 放大像素画**。LVGL 软件变换的 `MAX_BUF_SIZE` 只有 3840 字节，336 宽的 ARGB8888 输出每次只处理 2 行，一帧要上百次 malloc。正确做法见 `ui_pet.c`：帧变化时手动最近邻展开到 PSRAM 帧缓冲。

6. **A8 图像必须配 `image_recolor`**。LVGL 对 A8 走的是「用 recolor 作为绘制色」的分支，不设颜色会画成黑色。详见 `ui_splash.c`。

7. **`idf.py fullclean` 在本机会被安全钩子拦截**（批量删除保护，阈值 50 文件），导致 `build/` 处于半删除状态。改用 `idf.py -B build_clean build` 做等效的干净构建。

8. **向他人 fork 的 PR 分支推送**：本仓库遇到过 `maintainerCanModify=true` 的 PR，此时可以直接 `git push https://github.com/<fork-owner>/anyuepixel.git HEAD:<branch>`，无需对方授权。推送前先 `git push --dry-run` 确认权限。

9. **网络调用不得在 UI 任务里做**。`api_client` / `wifi_manager` 都是同步阻塞实现，只能在后台任务调用；UI 只读快照。这条已写入 `AGENTS.md`。

10. **NVS 只有 24 KB**。Wi-Fi 凭据 + 设置 + 宠物状态共用，多网络场景要留意容量。

---

## 7. 验证状态

| 项目 | 状态 |
|---|---|
| 全量编译（ESP-IDF v6.0.2） | **PASS**，0 error / 0 warning |
| 品牌字形还原（与原始 Logo 逐像素比对） | **PASS**，可见像素零丢失 |
| 宠物渲染（与 PIL 最近邻+合成逐位比对） | **PASS**，4 个单元零差异 |
| 开机/关机动画时长断言 | **PASS**（编译期 `_Static_assert`） |
| **所有实机功能** | **NOT TESTED**（从未烧录） |

烧录后优先验证：

1. 冷启动：Logo 动画 4.0 s → 宠物页正常显示，精灵不模糊
2. 宠物帧率：`scan`（120 ms/帧）与 `walk`（150 ms/帧）是否流畅
3. 轻触/滑动/摇晃是否都能正确触发，摇晃不误触
4. 关机失败回滚（用 `-DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1` 构建）
5. Wi-Fi 扫描/连接/重连，密码不泄漏到日志
6. 长时间运行：NVS 写入频率、内存是否泄漏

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

1. 先跑通 `idf.py -B build_clean build`，确认工具链正常
2. 读 `AGENTS.md` 的 §5（架构）、§6（素材）、§8（工作流）
3. 从**时钟天气**开始：前置条件最全，且能顺带把 JSON 解析与缓存层搭好，行情可直接复用
4. 每完成一个功能就更新 `README.md` 的进度表与 `AGENTS.md` 的相关约束
