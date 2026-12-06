# API 参考（API_REFERENCE）

所有密钥均为占位符，真实值只通过私下渠道交付。

## 1. 天气 — ShowAPI

- 官网：https://www.showapi.com
- Endpoint：`https://route.showapi.com/3540-1`
- 认证：查询参数 `appKey`
- 配置：`main/services/showapi_secrets.h` 的 `SHOWAPI_APP_KEY`
- 返回：实况天气、温度、湿度、AQI、城市
- 错误：401/403 鉴权失败；429 限流；5xx 服务异常
- 计费：以 ShowAPI 控制台为准，不在代码中硬编码

## 2. 股票 — DataBull

- Endpoint：`https://api.databull.cn/cn/stock/tick`
- 认证：`Authorization: Bearer <token>`
- 配置：`main/services/databull_secrets.h` 的 `DATABULL_API_TOKEN`
- 参数：股票代码（如 `SSE:000001`）
- 返回：最新价、涨跌幅等

## 3. ASR — DeepSeek

- 文档：https://api-docs.deepseek.com/guides/asr/
- Endpoint：`https://api.deepseek.com/v1/tools/asr`
- 认证：`Authorization: Bearer <key>`
- 请求：`multipart/form-data`，字段 `file`，文件名 `speech.wav`
- 音频：16 kHz / 16-bit / mono WAV
- 返回：`{request_id, text, duration_ms}`
- 限制：整文件上传，不支持流式；单文件 ≤8 MiB、≤120 s
- 计费：按音频时长，以官网为准

## 4. Chat — DeepSeek

- Endpoint：`https://api.deepseek.com/chat/completions`
- 认证：Bearer
- 模型：`deepseek-chat`（代码 `CHAT_MODEL`）
- 关键参数：`stream=true`、`thinking.type=disabled`、`safety_check.level=high`
- 语音路径：纯文本输出，`max_tokens=512`
- 文本路径：JSON `{screen_summary, full_answer}`
- 历史：RAM 4 轮

## 5. TTS — DeepSeek

- 文档：https://api-docs.deepseek.com/guides/tts/
- Endpoint：`https://api.deepseek.com/v1/tools/tts`
- 认证：Bearer
- 请求：`{text, voice_id, format:"pcm", filter_markdown:true}`
- 音色：`stella`（默认）、`tide`
- 返回：24 kHz / 16-bit / mono 裸 PCM
- 限制：≤10,000 billed chars；中文按 2 字计
- 已知问题：粤语文本实测按普通话发音，已隐藏粤语语音选项

## 6. 密钥管理

当前全部为编译期注入：

```c
#define DEEPSEEK_API_KEY "sk-..."
#define SHOWAPI_APP_KEY  "..."
#define DATABULL_API_TOKEN "..."
```

**更换 Key 需要重新编译并烧录。** 运行期 API 配置尚未实现，详见 `PROJECT_AUDIT.md` 与 `API_MAINTENANCE.md`。

## 7. 安全

- 不得把真实 Key 提交到 Git。
- 不得在日志打印 Authorization 或 Key。
- 公开发布固件必须用空 Key 构建，客户通过私下渠道配置。
- 当前无 NVS 加密/Flash 加密。
