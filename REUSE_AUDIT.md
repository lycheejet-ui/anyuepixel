> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# ESP32-S3-Touch-AMOLED-2.16 官方仓库源代码资产审计报告

> **审计对象**：本地参考仓库 `ESP32-S3-Touch-AMOLED-2.16/`（Git 提交 `e8e5d13`）及已解析托管组件 `anyue-pixel-buddy/managed_components/`  
> **目标产品**：**ANYUE PIXEL BUDDY V1**（角色“小悦”驱动的数字宠物与 DeepSeek 语音助手、时钟与实时天气、股票行情）  
> **审计原则**：严格以磁盘实际存在的源代码与构建配置文件为依据；仅存在于出厂二进制镜像中的符号，绝不视为“已有公开源码”。本审计全程只读，未修改任何官方仓库文件或 `anyue-pixel-buddy/` 基线工程。

---

## 一、审计范围与核心结论

1. **硬件 BSP 与核心外设驱动高度可复用**：
   - 官方托管板级组件 `waveshare/esp32_s3_touch_amoled_2_16`（`2.0.1`）已完整封装 CO5300 480×480 QSPI AMOLED 显示、CST9220 触摸（底层 `waveshare/esp_lcd_touch_cst9217` `2.0.0`）、共享 I²C1（SCL=GPIO14, SDA=GPIO15）、I²S1（ES8311 + ES7210 + GPIO46 功放使能）以及 SPIFFS/SD 接口，许可证均为商业友好的 **Apache-2.0**。
   - QMI8658 IMU（`04_Immersive_block`）、AXP2101 PMU（`01_AXP2101` + `XPowersLib`）均有完整参考源码，可通过共享 I²C 总线 `bsp_i2c_get_handle()` 复用。
   - PCF85063ATL RTC 在 ESP-IDF 示例中无对应源码，仅在 Arduino `SensorLib` 中提供寄存器参考与数据手册，后续需在共享 I²C 上编写轻量 ESP-IDF `i2c_master` 驱动。

2. **出厂固件内置应用均未开源（关键核查结论）**：
   - 出厂恢复固件 `ESP32-S3-Touch-AMOLED-2.16_FactoryOnly_20261030.bin` 中虽然可以检出 `Calculator`、`MusicPlayer`、`Recorder`、`Settings`、`XiaozhiApp`（AI 对话）等应用路径字符串，但**本仓库没有任何对应的公开应用源码**。
   - 官方文档 `docs/firmware_ZH.md` 与 `firmware/README_ZH.md` 已明确说明：*“该出厂镜像的源代码和构建说明目前未包含在本仓库中”*。
   - `examples/esp-idf/03_esp-brookesia/` 源码树中**实际只包含 1 个注册应用**——`SquarelineDemo`（纯静态界面原型），不包含真实业务应用。

3. **系统框架结论：不采用 ESP-Brookesia**：
   - 综合依赖版本冲突（`lvgl 9.4.*` / `esp_mmap_assets 1.3.*` vs 已验证基线 `lvgl 9.6.0` / `esp_mmap_assets 2.0.1`）、产品形态差异、内存开销与维护成本，**建议不采用 ESP-Brookesia 作为安粤产品系统框架**，而是在已验证的 `ESP-IDF v6.0.2 + BSP 2.0.1 + esp_lvgl_adapter 0.6.4 + LVGL 9.6.0` 基线上构建轻量级自研 UI Shell 与模块分层架构。

---

## 二、源码资产总览表

| 文件 / 组件路径 | 功能说明 | 是否有完整源码 | 是否可直接复用 | 许可证 | 对 ANYUE PIXEL BUDDY 的建议 |
| --- | --- | --- | --- | --- | --- |
| `anyue-pixel-buddy/managed_components/waveshare__esp32_s3_touch_amoled_2_16/`（`2.0.1`） | 官方托管 BSP：CO5300 QSPI 显示、CST9220 触摸、共享 I²C1 (`GPIO14/15`)、ES8311/ES7210 I²S1 音频、SPIFFS/SD 挂载 | 是（完整 C 源码） | **是**（已接入） | Apache-2.0 | **直接作为硬件基线复用**；不修改 BSP 源码，在 `board_display.c` 直接调用 `esp_lv_adapter_lock()` 规避 `bsp_display_lock()` 返回值反转陷阱。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/02_lvgl_demo_v9/` | 最简 LVGL 9 启动示例（26 行 `main.c`），调用上游 `lvgl/lvgl` 内置 Benchmark/Widgets/Music 演示及 `partitions.csv` / `sdkconfig.defaults` | 是（完整入口 + 上游 LVGL demos） | 配置与初始化范式可直接复用；Demo 代码仅作参考 | 仓库 Apache-2.0；LVGL MIT | **第一阶段已复用**其分区表、PSRAM/LVGL 配置及 `-Wno-attributes` 编译选项；控件写法可参考 `lvgl/demos/`，不引入 Demo 到产品固件。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/03_esp-brookesia/components/brookesia_core/` | 随附 `0.6.0-beta2` 类手机系统框架（`Phone`、`AppLauncher`、`StatusBar`、`NavigationBar`、`RecentsScreen`、`Gesture`、插件注册、`StorageNVS`、已禁用的 Coze `ai_framework`） | 是（本地随附上游树） | **不建议直接复用**（锁定 `lvgl 9.4.*`、`esp_mmap_assets 1.3.*`，拉入 `esp-boost`） | Apache-2.0（所依赖 `esp-boost` 本地未拉取，引入前须核实其许可证） | **不采用为产品系统框架**；仅借鉴其“统一页面生命周期钩子 + 集中 LVGL 锁封装”思路。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/03_esp-brookesia/components/brookesia_app_squareline_demo/` | SquareLine Studio 导出的纯静态演示应用（`splash/clock/call/chat/music_player/alarm/weather` 7 个页面） | 是（静态 UI C 源码） | **否**（无真实逻辑、浅色手机风格静态图） | Apache-2.0 | **不复用**；注意其中的 `ui_screen_music_player.c`、`ui_screen_weather.c` 等仅是静态展示，并非出厂固件真实应用。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/04_Immersive_block/main/main.c` | QMI8658 六轴 IMU 初始化（共享 I²C `0x6B`）、水平零偏校准、死区过滤与姿态控制图形移动 | 是（524 行完整 C 源码；驱动为托管组件 `waveshare/qmi8658`） | **部分复用**（传感器配置与校准/死区逻辑可复用，UI/按键不可照搬） | 示例 Apache-2.0（`waveshare/qmi8658` 本地未拉取，接入时须核实 LICENSE） | **供数字宠物“小悦”摇晃/倾斜交互复用**；保留 `bsp_i2c_get_handle()` 复用与 `#undef M_PI`（IDF v6 兼容），**禁止**照搬占用 `GPIO0`（BOOT 键）与跨线程直调 LVGL。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/05_Spec_Analyzer/main/main.c` | ES7210 双麦录音（16 kHz / 16-bit / 2ch）+ `esp-dsp` FFT + LVGL Canvas 实时频谱 | 是（201 行完整 C 源码） | **参考复用**（采样参数与读流循环可参考） | 示例 Apache-2.0（`espressif/esp-dsp` 本地未拉取，引入前核实） | **供语音助手“小悦”参考 16 kHz 双麦采集**；V1 为按键录音上传，不需要 FFT 频谱绘制。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/05_Spec_Analyzer/components/bsp_extra/` | 对 `bsp_audio_codec_speaker_init()` / `bsp_audio_codec_microphone_init()` 的二次封装，并绑定 `esp-audio-player` 与 `esp-file-iterator` | 是（259 行完整 C 源码） | **不建议整包复用**（官方 `docs/components_ZH.md` 已注明仅为频谱演示胶水代码） | `bsp_extra` Apache-2.0（外部依赖 `chmorgan/*` 本地未拉取） | **不整包引入**；直接在自研音频服务中使用官方 BSP + `espressif/esp_codec_dev`（Apache-2.0），仅参考其 `24.0 dB` 麦增益与静音/音量恢复技巧。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/esp-idf/01_AXP2101/`（含 `components/XPowersLib/`） | AXP2101 PMU（`0x34`）初始化、电池电量/充放电状态/电压温度读取、`disableTSPinMeasure()` | 是（完整 C++ 源码 + 本地 `XPowersLib`） | **可复用 `XPowersLib` 及配置逻辑，需改造 I²C 挂载** | 示例 Apache-2.0；`XPowersLib` MIT | **第二阶段电源管理复用**；必须将独立 `i2c_new_master_bus` 改为复用 `bsp_i2c_get_handle()`，并保留 `disableTSPinMeasure()`。 |
| `ESP32-S3-Touch-AMOLED-2.16/examples/arduino/` 及 `libraries/SensorLib/` | Arduino 平台外设演示与 `SensorPCF85063.hpp` / `PCF85063A.pdf` | 是（Arduino C++ 源码 + 数据手册） | **否**（Arduino 框架不直接用于 ESP-IDF） | 仓库 Apache-2.0；`SensorLib` MIT | **仅作寄存器参考**；特别用于第二阶段基于 `bsp_i2c_get_handle()` 编写轻量 ESP-IDF 版 PCF85063ATL RTC 驱动。 |
| `ESP32-S3-Touch-AMOLED-2.16/firmware/*.bin` | 出厂恢复完整合并固件镜像（`20260318` 与 `20261030`） | **否（仅二进制 `.bin`）** | **否** | 无对应源码与构建说明 | **仅作刷回出厂演示的恢复固件**，不可将其中界面或功能当成已有开源代码。 |

---

## 三、重点模块深度剖析

### 3.1 `examples/esp-idf/03_esp-brookesia/` 七项专项核查

1. **Brookesia 系统初始化**（`main/main.cpp`、`systems/phone/esp_brookesia_phone.cpp`）：
   - 初始化流程为：`bsp_display_start()` → `bsp_display_backlight_on()` → `LvLock::registerCallbacks(...)` → `new Phone()` → `phone->begin()` → `initAppFromRegistry()` / `installAppFromRegistry()` → 创建 `lv_timer_create` 每秒刷新状态栏时间。
   - **样式表细节**：虽然 `brookesia_core/systems/phone/stylesheets/480_480/dark/stylesheet.hpp` 存在 480×480 深色样式表，但 `03_esp-brookesia/main/main.cpp` 中未显式调用 `addStylesheet` / `activateStylesheet`，`Phone::begin()` 会优先按屏幕尺寸查找已注册样式表，未找到时回退使用内置 `_default_stylesheet_dark`。
   - **LVGL 锁细节**：`main/main.cpp` 中 `LvLock::registerCallbacks` 通过判断 `bsp_display_lock(timeout_ms) == ESP_OK` 才恰好正确（因为官方 BSP v2.0.1 中 `bsp_display_lock` 错误地将 `esp_err_t` 直接作为 `bool` 返回，成功时返回 `0`）。

2. **桌面和应用启动器**（`systems/phone/esp_brookesia_phone_display.*`）：
   - `systems::phone::Display` 在主屏上组装四个手机式 UI 部件：`StatusBar`（顶部状态栏，含电池/Wi-Fi/时间/内存标签）、`NavigationBar`（底部虚拟按键栏）、`AppLauncher`（多页桌面图标宫格）、`RecentsScreen`（多任务卡片预览与滑删）。

3. **应用注册机制**（`systems/base/esp_brookesia_base_app.hpp`、`esp_brookesia_base_manager.cpp`）：
   - 通过 `esp_utils::PluginRegistry<systems::base::App>` 实现静态全局插件自注册：应用 `.cpp` 末尾使用 `ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, ClassName, APP_NAME, ...)` 注册构造函数。
   - 启动时 `Phone::initAppFromRegistry()` 遍历注册表创建实例，`installAppFromRegistry()` 调用 `installApp()` 分配自增 `id`、计算可视区域 `getAppVisualArea()`，并向 `AppLauncher` 添加桌面图标。

4. **应用生命周期（启动、暂停、退出与资源释放）**（`esp_brookesia_base_app.*`、`esp_brookesia_base_manager.cpp`、`esp_brookesia_phone_manager.cpp`）：
   - 应用继承 `systems::phone::App`，必须实现 `run()` 和 `back()`，可选覆写 `init()`、`deinit()`、`pause()`、`resume()`、`close()`、`cleanResource()`。
   - **启动与上限**：`Manager::startApp(id)` 若发现应用已在 `_id_running_app_map` 则走 `processAppResume()`；否则若达到 `max_running_num` 上限，会强制关闭最早运行的应用后再 `processAppRun()`。
   - **暂停与快照**：`processAppPause()` 若开启 `enable_app_save_snapshot`（且 `CONFIG_LV_USE_SNAPSHOT=y`），会调用 `lv_snapshot_take_to_draw_buf()` 生成整屏截图缓冲（480×480×16bpp 约 **460 KB** 显存/PSRAM）。
   - **退出与资源回收边界**：应用在 `back()` 中调用 `notifyCoreClosed()` 触发关闭。当 `enable_recycle_resource` 为 1 时，`App::startRecordResource()` / `endRecordResource()` 会自动追踪并释放 `run()` / `pause()` 期间创建的 **LVGL Screen、Timer 与 Animation**；但**不会**自动释放 FreeRTOS 任务、HTTP/Socket 连接、音频句柄或传感器资源，这些仍必须由应用在 `close()` / `cleanResource()` 中手动管理。

5. **触摸事件和页面导航**（`systems/phone/widgets/gesture/esp_brookesia_gesture.*`、`esp_brookesia_phone_manager.*`）：
   - `Gesture` 在系统顶层创建透明事件层，定时读取触摸点坐标并识别边缘区域（`AREA_TOP/BOTTOM/LEFT/RIGHT_EDGE`）与滑动方向（`DIR_UP/DOWN/LEFT/RIGHT`），驱动边缘指示条动画并通过 `Context::sendNavigateEvent()` 派发 `BACK`、`HOME`、`RECENTS_SCREEN`。
   - 核查 `stylesheets/480_480/dark/stylesheet.hpp` 可见：480×480 模式下默认 `enable_gesture = 1`、`enable_gesture_navigation_back = 0`（禁用左右侧滑返回）、`navigation_bar.visual_mode = HIDE`。

6. **共享服务和应用间通信**（`brookesia_core/services/`、`systems/base/esp_brookesia_base_event.hpp`、`brookesia_core/ai_framework/`）：
   - **`services/` 目录现状**：本地树中**仅有 1 个服务**——`StorageNVS`（内部通过 `boost::thread` 线程队列 + `boost::signals2` 广播 NVS 变更），且在 `03_esp-brookesia/sdkconfig.defaults` 第 33 行被显式禁用（`CONFIG_ESP_BROOKESIA_ENABLE_SERVICES=n`）。不存在音频服务、天气服务、股票服务、RTC/SNTP 服务或应用间服务总线。
   - **应用间通信**：仅提供底层的 `systems::base::Event`（`void *object` + `ID` + `void *param` 函数指针回调）和 `Context::_event_obj` 上的 LVGL 事件广播，无类型安全的消息/状态管理机制。
   - **`ai_framework/` 现状**：内置 `agent/`（`coze_chat_app.cpp` + `esp_gmf_*`）与 `expression/`，**绑定的后端是 Coze（扣子）**，既不是小智 AI 也不是 DeepSeek；且 `03_esp-brookesia/sdkconfig.defaults`（`CONFIG_ESP_BROOKESIA_ENABLE_AI_FRAMEWORK=n`）及 `brookesia_core/idf_component.yml` 已明确将其禁用并从依赖图剔除（注释注明：本地 Brookesia 分支尚未与 IDF v6 同步）。

7. **源码中实际包含的应用**：
   - 经全目录及 `ESP_UTILS_REGISTER_PLUGIN` 宏检索，**`03_esp-brookesia` 源码中实际只包含 1 个应用**：`components/brookesia_app_squareline_demo/`（注册名 `"Squareline"`）。
   - 该应用内部 `ui/screens/` 下的 7 个文件（`ui_screen_splash.c`、`ui_screen_clock.c`、`ui_screen_call.c`、`ui_screen_chat.c`、`ui_screen_music_player.c`、`ui_screen_alarm.c`、`ui_screen_weather.c`）均为 SquareLine Studio 导出的纯静态界面展示，无任何联网、音频、闹钟或业务逻辑。

---

### 3.2 `02_lvgl_demo_v9` 核查

- `examples/esp-idf/02_lvgl_demo_v9/main/main.c` 仅 26 行：调用 `bsp_display_start()` → `bsp_display_lock(-1)` → `lv_demo_benchmark()` → `bsp_display_unlock()`。
- 其所有 UI 控件与交互演示全部来自上游组件 `lvgl/lvgl`（`9.6.0`）的 `demos/` 目录，并非微雪针对特定业务编写的页面。
- **可复用价值**：工程骨架（`partitions.csv`、`sdkconfig.defaults`、`idf_component.yml`、`main/CMakeLists.txt` 中的 `-Wno-attributes` 规避项）是本块开发板在 ESP-IDF `v6.0.2` 下已验证通过的最小基线，已完整复用到 `anyue-pixel-buddy/`。

---

### 3.3 `04_Immersive_block` 核查（QMI8658 IMU）

- **驱动来源**：通过 `idf_component.yml` 引入托管组件 `waveshare/qmi8658`（`version: "*"`），代码位于 `examples/esp-idf/04_Immersive_block/main/main.c`。
- **关键可复用逻辑**：
  - 复用 BSP 共享 I²C：`bus_handle = bsp_i2c_get_handle()`，器件地址 `QMI8658_ADDRESS_HIGH`（`0x6B`）。
  - IDF v6 兼容：`#ifdef M_PI / #undef M_PI` 后再 `#include "qmi8658.h"`（避开与 picolibc `math.h` 宏重定义冲突）。
  - 量程与采样配置：`QMI8658_ACCEL_RANGE_8G`、`QMI8658_ACCEL_ODR_500HZ`、`qmi8658_set_accel_unit_mps2(dev, true)`、`QMI8658_CTRL5 = 0x03`。
  - 姿态算法：`perform_level_calibration()` 采样 200 次计算静止零偏与波动范围，`apply_calibration_and_deadzone()` 应用 `0.05` m/s² 死区滤波。
- **不可照搬的缺陷**：
  1. 示例将 `GPIO_NUM_0`（BOOT 下载脚）绑定为重校准中断按键，违反项目硬件引脚规范（应使用板载用户键 `GPIO18` 或触摸 UI）；
  2. 示例直接在 FreeRTOS 任务 `shapes_update_task` 中调用 `lv_obj_set_pos()` 更新界面，且判断 `bsp_display_lock(...) == ESP_OK`（恰好配合了 BSP 的错误返回类型，但语义混乱）；在安粤工程中应通过队列将手势/倾斜事件发往 UI 层或使用自研 `board_display_lock()`。

---

### 3.4 `05_Spec_Analyzer` 核查（ES7210 / ES8311 / I²S / 音频）

- **音频架构**：`main/main.c` 调用 `components/bsp_extra/` 封装，而 `bsp_extra` 底层直接调用官方 BSP 的 `bsp_audio_codec_speaker_init()`（ES8311 DAC + `GPIO46` 功放控制）和 `bsp_audio_codec_microphone_init()`（ES7210 ADC），两者共用 `I2S_NUM_1`（MCLK=42, SCLK=9, LRCK=45, DOUT=8, DIN=10）。
- **已验证参数**（来自 `bsp_extra/include/bsp_board_extra.h` 与 `src/bsp_board_extra.c`）：
  - 采样率 `16000 Hz`、位宽 `16-bit`、通道数 `2`（`I2S_SLOT_MODE_STEREO`），MIC 输入增益 `24.0 dB`，默认输出音量 `60`。
  - 录音读流使用 `esp_codec_dev_read()`，播放写流使用 `esp_codec_dev_write()`，静音解除后需恢复 `esp_codec_dev_set_out_vol()`（因为 ES8311 硬件静音会清零音量寄存器）。
- **复用边界**：
  - 官方 `docs/components_ZH.md` 明确说明：`bsp_extra` 是频谱分析仪示例的胶水代码，**不是已声明的可复用组件**；且其内部存在较多告警抑制选项并耦合了第三方文件播放器依赖（`chmorgan/esp-audio-player`、`chmorgan/esp-file-iterator`）。
  - 对于 ANYUE V1 语音助手“小悦”（按键录音→整段上传→接收后端 TTS 音频播放），**应直接在 `services/audio/` 中调用官方 BSP + `espressif/esp_codec_dev`**，不整包复制 `bsp_extra`。

---

## 四、出厂固件应用 vs 本地公开源码逐项核对

对出厂固件二进制 `firmware/ESP32-S3-Touch-AMOLED-2.16_FactoryOnly_20261030.bin` 进行只读字符串核查，可确认出厂镜像中编译进了以下组件路径符号，但在本仓库源码树中**全部未公开源代码**：

| 出厂固件中出现的应用 | 出厂二进制中的符号/路径证据 | 本地仓库是否存在公开源码 | 实际情况说明 |
| --- | --- | --- | --- |
| **Calculator** | `./components/brookesia_app_calculator/esp_brookesia_app_calculator.cpp` | **否（无源码）** | 仅存在于出厂 `.bin` 镜像；`03_esp-brookesia/components/` 下无此目录。 |
| **MusicPlayer** | `./components/MusicPlayer/MusicPlayer.cpp` | **否（无真实源码）** | 仅存在于出厂 `.bin` 镜像。注意 `SquarelineDemo` 中的 `ui_screen_music_player.c` 只是静态界面切图，无任何音频解码或播放逻辑。 |
| **Recorder** | `./components/Recorder/Recorder.cpp` | **否（无源码）** | 仅存在于出厂 `.bin` 镜像；可用 ES7210 录音参考为 `05_Spec_Analyzer`（非图形录音机应用）。 |
| **Settings** | `./components/Settings/Settings.cpp`、`StoragePage.cpp`、`WlanPage.cpp` | **否（无源码）** | 仅存在于出厂 `.bin` 镜像。`brookesia_core` 内仅 `systems/speaker/widgets/quick_settings/` 含音箱快捷控件，非出厂 Settings 应用。 |
| **AIChats / 小智 AI** | `./components/XiaozhiApp/XiaozhiApp.cpp`、`XiaozhiActivationPrompt.cpp`、`./managed_components/78__xiaozhi-fonts/`、`espressif__esp-sr` | **否（无源码）** | 仅存在于出厂 `.bin` 镜像；仓库内既无 `XiaozhiApp` 源码，也无小智字库或语音交互协议实现。`brookesia_core/ai_framework` 为已禁用的 Coze 框架，与小智 AI 无关。 |
| **其他出厂应用** | `ButtonTest.cpp`、`Gallery.cpp`、`Gravitysphere.cpp`、`Motion.cpp`、`Pomodoro.cpp`、`Reader.cpp`、`SpecAnalyzer.cpp`、`VideoPlayer.cpp`、`Drawpanel.cpp` | **否（无 Brookesia 版源码）** | `SpecAnalyzer` 仅有独立非 Brookesia 版示例（`05_Spec_Analyzer`）；其余应用均无任何公开源码。 |

---

## 五、第三方依赖许可证审计

| 组件 / 依赖名称 | 版本 | 许可证类型 | 商用合规性（广州安粤产品） | 核查来源与注意事项 |
| --- | --- | --- | --- | --- |
| **Waveshare 官方仓库** | `e8e5d13` | **Apache-2.0** | 许可商用 | 根目录 `LICENSE`；需保留版权与许可证文本，遵循文档中开源生态要求。 |
| **`waveshare/esp32_s3_touch_amoled_2_16`** | `2.0.1` | **Apache-2.0** | 许可商用 | `anyue-pixel-buddy/managed_components/waveshare__esp32_s3_touch_amoled_2_16/LICENSE`。 |
| **`waveshare/esp_lcd_touch_cst9217`** | `2.0.0` | **Apache-2.0** | 许可商用 | `anyue-pixel-buddy/managed_components/waveshare__esp_lcd_touch_cst9217/license.txt`。 |
| **`LVGL` (`lvgl/lvgl`)** | `9.6.0` | **MIT** | 许可商用 | `anyue-pixel-buddy/managed_components/lvgl__lvgl/LICENCE.txt`；若启用内置第三方解码库（如 FreeType/libpng），需保留对应宽松许可文本。 |
| **乐鑫显示与音频基础组件**（`esp_lvgl_adapter`、`esp_lcd_co5300`、`esp_lcd_touch`、`esp_codec_dev`） | `0.6.4` / `2.2.0` / `1.2.1` / `1.5.11` | **Apache-2.0** | 许可商用 | 已在 `anyue-pixel-buddy/managed_components/` 下逐一核对各 `LICENSE` / `license.txt` 及头文件 SPDX 声明。 |
| **ESP-Brookesia**（`brookesia_core`、`brookesia_app_squareline_demo`） | `0.6.0-beta2` | **Apache-2.0** | 许可商用（框架本身） | 头文件全部声明 `SPDX-License-Identifier: Apache-2.0`；但其强依赖 `espressif/esp-boost`（本地未拉取），引入前须核实其实际随附许可证。 |
| **`XPowersLib`**（AXP2101 驱动） | 本地随附 | **MIT** | 许可商用 | `01_AXP2101/components/XPowersLib/src/XPowersLib.h`（MIT）；商用安全，注意保留 MIT 版权声明。 |
| **`SensorLib`**（Arduino 参考库） | 本地随附 | **MIT** | 许可商用（仅参考） | `examples/arduino/libraries/SensorLib/LICENSE`。 |
| **`waveshare/qmi8658`**（IMU 驱动） | 待拉取 | **待在引入后本地核实** | — | `04_Immersive_block` 未编译故本地无 `managed_components/`；第二阶段写入 `idf_component.yml` 并拉取后立即核查 `LICENSE`。 |
| **`chmorgan/esp-audio-player` & `esp-file-iterator`** | `1.1.0` / `1.0.0` | **未拉取（不建议引入）** | — | 随 `05_Spec_Analyzer` 引入；因 V1 采用 `esp_codec_dev` 流式读写，无需引入这两个组件。 |
| **小智 AI 相关组件**（`XiaozhiApp` / `78__xiaozhi-fonts`） | — | **无源码（仅闭源二进制）** | **不适用 / 禁止提取** | 仓库未开源；且 ANYUE V1 已明确基于自有 HTTPS 网关调用 DeepSeek ASR/LLM/TTS，与小智平台无关。 |

---

## 六、架构选型建议：是否采用 ESP-Brookesia 作为安粤产品系统框架？

### 结论：**明确不建议采用 ESP-Brookesia，建议采用轻量级自研 UI Shell + 应用路由架构。**

### 工程依据

1. **依赖版本与基线直接冲突**：
   - 仓库随附的 `brookesia_core 0.6.0-beta2` 在 `idf_component.yml` 中约束 `lvgl/lvgl: 9.4.*`、`esp_mmap_assets: 1.3.*`，并依赖 `esp-boost` 与 `image_player`，这与已在 ESP-IDF `v6.0.2` 验证通过的 `BSP 2.0.1 + esp_lvgl_adapter 0.6.4 + lvgl 9.6.0 + esp_mmap_assets 2.0.1` 存在版本冲突。强行引入会破坏当前已验证稳定的显示与触摸基线。

2. **产品形态与 UX 目标不匹配**：
   - Brookesia `Phone` 的核心隐喻是“手机操作系统”（图标启动器 + 顶部手机状态栏 + 最近任务卡片栈 + 手机边缘防误触手势遮罩）。
   - 而 `PRODUCT_SPEC.md` 定义的 **ANYUE PIXEL BUDDY** 是一台 2.16 英寸（480×480）品牌桌面伴侣：核心体验是**简洁直达的主界面（小悦与关键信息摘要）+ 4 个固定一级应用**，强调一臂距离可触控、克制的转场与品牌视觉一致性，不需要多任务快照管理或手机桌面图标页。

3. **内存与性能开销无谓增加**：
   - Brookesia 默认依赖 `boost::thread` / `boost::signals2` 与大量 C++ 动态对象容器，且若开启多任务快照，单次截图缓冲即占用约 `480 × 480 × 2 ≈ 460 KB` PSRAM，还需在应用退出时承担资源回收漏网的风险。

4. **无实质业务资产可“搭便车”**：
   - 如前文核查，仓库内的 Brookesia 示例仅有 1 个纯静态 `SquarelineDemo`；其 `services/` 仅有被禁用的 `StorageNVS`；其 `ai_framework/` 为绑死 Coze 的框架且已被禁用。使用 Brookesia 无法节省“小悦宠物状态机、天气/股票 HTTPS 网关客户端、小悦 DeepSeek 语音交互、本地待办/提醒/笔记存储”四个核心应用的开发量。

### 推荐替代方案（面向第二阶段起的工程演进）

在已跑通的 `anyue-pixel-buddy/`（`ESP-IDF v6.0.2` + `waveshare/esp32_s3_touch_amoled_2_16 2.0.1` + `esp_lvgl_adapter 0.6.4` + `LVGL 9.6.0`）之上，采用**纯 C / 轻量 C++ 分层架构**：

```text
anyue-pixel-buddy/main/
├── board/          # 板级硬件封装（显示/触摸锁、共享 I2C、PMU AXP2101、IMU QMI8658、RTC PCF85063、Audio ES8311/ES7210）
├── services/       # 无 UI 后台服务（Wi-Fi、SNTP/RTC 时钟、HTTPS 网关客户端、本地 NVS/SPIFFS 数据存储、录音上传状态机）
├── ui/             # 全局主题（深海军蓝/安粤红/青色）、中文字体管理、4 应用统一 Shell 与轻量页面路由（enter/exit/tick）
└── apps/           # V1 四大核心应用模块（pet / clock_weather / market / assistant）
```

- **借鉴 Brookesia 的精华而不背负包袱**：参考其 `App` 生命周期接口（统一 `on_create / on_enter / on_exit / on_event`）和集中的 `board_display_lock()` 封装；后台任务与 UI 之间严格通过 FreeRTOS 队列/事件通信，零 `boost` 依赖、零框架锁定风险，完全契合 V1 产品规范。
