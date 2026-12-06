# 系统架构（ARCHITECTURE）

## 1. 硬件结构

```
ESP32-S3R8 (8MB PSRAM / 16MB Flash)
 ├─ CO5300 AMOLED 480×480 (QSPI)
 ├─ 电容触摸 (I2C)
 ├─ ES8311 扬声器 Codec ── I2S TX
 ├─ ES7210 双麦 ADC     ── I2S RX
 ├─ QMI8658 IMU (I2C)
 ├─ PMU / 充电管理 (I2C)
 └─ USB-Serial/JTAG
```

麦克风与扬声器共享 I2S 资源，`board_audio.c` 用互斥锁保证半双工。

## 2. 软件分层

```
UI Task (LVGL)
  ├─ ui_shell / ui_navigation / ui_gesture
  ├─ ui_mascot / ui_weather_calendar / ui_market / ui_voice
  └─ ui_settings
Services
  ├─ weather_service  → ShowAPI
  ├─ market_service   → DataBull
  ├─ chat_service     → DeepSeek Chat (SSE)
  ├─ voice_pipeline   → ASR → Chat → TTS → board_audio
  ├─ calendar_service → 农历/宜忌
  └─ settings_store   → NVS
Board
  ├─ board_display / board_audio / board_imu / board_pmu / board_rtc
```

## 3. 页面关系

```
[笑虾虾] ⇄ [天气与日历] ⇄ [股票行情] ⇄ [笑虾虾语音]
      ↑ 上滑设置 / 下滑返回；单击天气页切换日历覆盖层
```

## 4. 语音流程

```
按住 → ES7210 录音 16k/16bit/mono → WAV
  → ASR multipart 上传
  → Chat SSE（thinking disabled）
  → 句子切分 → TTS 合并窗口 → HTTP PCM 24k
  → 重采样 16k → PCM ring → ES8311 播放
```

页面离开：`ui_voice_set_active(false)` → `assistant_ui_on_leave()` → `voice_pipeline_cancel()`：
取消网络、停播、清空 ring、失效会话代际、回到 IDLE。

## 5. 任务与通信

| 任务 | 职责 |
|---|---|
| UI Task | 所有 LVGL 操作、页面生命周期 |
| voice_pipe | 录音/ASR/Chat/TTS 编排 |
| tts_prod | 句子合并与 TTS 请求 |
| tts_play | 环形缓冲消费与 I2S 写 |
| chat worker | V1 文本对话 |
| weather/market | 网络请求与快照 |

UI 只读快照，不直接做网络/音频。

## 6. API 配置现状

当前为编译期密钥，无运行期配置。目标架构（未实现）：

```
设置 → API 管理 → 临时 AP + HTTP 配置页
  → 表单校验 → 连接测试 → 双份 NVS 原子提交 → 重启服务
```

## 7. 存储

- NVS namespace `anyue_cfg`：亮度、音量、静音、息屏、城市、股票、语言、时钟制式。
- 语音历史仅 RAM，4 轮，不落盘。
- 录音不落盘。
