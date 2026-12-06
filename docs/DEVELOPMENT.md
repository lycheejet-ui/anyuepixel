# 开发文档（DEVELOPMENT）

## 1. 硬件

- **ESP32-S3R8**（ESP32-S3-Touch-AMOLED-2.16）
- 8 MB PSRAM，16 MB Flash
- Waveshare ESP32-S3-Touch-AMOLED-2.16，BSP `waveshare/esp32_s3_touch_amoled_2_16` 2.0.1
- 480×480 CO5300 AMOLED，电容触摸
- ES8311 扬声器 + ES7210 双麦，共享 I2S
- QMI8658 IMU

## 2. 环境

- ESP-IDF v6.0.2
- LVGL 9.x
- Python 3、`idf.py`

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
cd anyue-pixel-buddy
idf.py -B build_clean build
```

烧录：

```bash
idf.py -B build_clean -p /dev/cu.usbmodem101 flash
```

## 3. 目录

```
main/
  app_main.c            启动顺序
  board/                BSP 封装：显示、音频、IMU、RTC、PMU
  ui/                   四个全屏页面、手势、设置、字体资源
  services/             天气、股票、语音、聊天、设置、日历
  ui/assets/            笑虾虾动画包与字体
tests/host/             主机侧单元测试
tools/                  字体生成、资源工具
```

## 4. 启动顺序

`app_main.c`：NVS → 设置 → 显示 → 触摸 → 音频 → Wi-Fi → 时间 → 服务 → UI Shell。

## 5. 密钥配置

复制示例文件后填入本地值，**不得提交**：

```bash
cp main/services/deepseek_secrets.example.h main/services/deepseek_secrets.h
cp main/services/showapi_secrets.example.h main/services/showapi_secrets.h
cp main/services/databull_secrets.example.h main/services/databull_secrets.h
```

当前为编译期注入，换 Key 必须重新编译。运行期 API 配置尚未实现（见 `PROJECT_AUDIT.md`）。

## 6. 测试

```bash
./tests/host/run_tests.sh
```

覆盖日历、天气、行情、手势、聊天协议、SSE、重采样、字体覆盖等。

## 7. 语音链路

- `voice_pipeline.c`：按住说话 → 录音 → ASR → SSE Chat → 句子级 TTS → 播放。
- `deepseek_asr.c`：multipart 上传 16 kHz WAV。
- `deepseek_chat_stream.c`：SSE，`thinking.type=disabled`。
- `deepseek_tts.c`：HTTP 流式 PCM，24k→16k 重采样。
- `pcm_ring.c`：PSRAM 环形缓冲，150 ms 预缓冲。
- 页面离开：`voice_pipeline_cancel()` 取消并失效会话代际。

## 8. 常见问题

| 现象 | 检查 |
|---|---|
| ASR 卡 7 s | `DNS 未就绪`，检查路由器 DNS |
| ASR 上传慢 | 关闭 Wi-Fi 省电；看 `ASR 连接建立/上传结束` |
| 按钮回来后不响应 | 会话代际、`voice_pipeline_cancel`、页面 active |
| TTS 多请求 | `TTS 合并 N 段` 日志 |
| 缺字 | 重新运行 `python3 tools/gen_cjk_fonts.py` |

## 9. 发布

见 `docs/RELEASE_PROCESS.md`。
