# API 配置与维护手册

## 1. 当前状态

本版本已加入设备端 API 配置入口：

1. 设置 → API 设置；
2. 设备开启 `ANYUE-Setup-XXXX` 热点；
3. 手机连接后访问 `http://192.168.4.1`；
4. 选择服务，填新 Key；
5. 测试并保存到 NVS。

注意：该功能已编译通过，但尚未完成实体机与手机浏览器验证；正式交付前需实测。

## 2. 当前使用的 API

| 服务 | Provider | 用途 | 密钥文件 |
|---|---|---|---|
| 天气 | ShowAPI | 实况/AQI | `main/services/showapi_secrets.h` |
| 股票 | DataBull | 行情 | `main/services/databull_secrets.h` |
| ASR | DeepSeek | 语音识别 | `main/services/deepseek_secrets.h` |
| Chat | DeepSeek | 对话 | 同上 |
| TTS | DeepSeek | 语音合成 | 同上 |

三把 DeepSeek Key 可以不同，但当前代码共用 `DEEPSEEK_API_KEY` 一个宏。

## 3. 临时更换流程（需开发人员）

```bash
cd anyue-pixel-buddy
cp main/services/deepseek_secrets.example.h main/services/deepseek_secrets.h
# 编辑 DEEPSEEK_API_KEY
idf.py -B build_clean build
idf.py -B build_clean -p /dev/cu.usbmodem101 flash
```

验证：

- 语音问一句，确认 ASR/Chat/TTS 正常；
- 天气页刷新，确认 ShowAPI Key 正常；
- 股票页刷新，确认 DataBull Token 正常。

## 4. 设备端配置流程

1. 设置 → API 设置，记录屏幕上的 SSID / PASS / URL；
2. 手机连接该热点（会提示无互联网，选择保持）；
3. 浏览器打开 `http://192.168.4.1`；
4. 页面显示五项服务及配置状态（旧 Key 只显示后四位）；
5. 输入新 Key，必要时改 Endpoint/Model；
6. 点「测试并保存」，设备用新配置发一次真实请求；
7. 成功后写入 NVS 双槽并切换活动指针；失败保留旧配置；
8. 点「退出」关闭热点，恢复 STA。

限制：测试为同步执行，最长约 20 秒；ASR 测试使用 0.3 秒静音 WAV，只验证鉴权与协议。

## 5. 日常维护建议

- 每月登录各 Provider 控制台检查余额与调用量；
- 额度剩余 20% 时准备新 Key；
- 不同服务使用不同 Key，便于单独撤销；
- Key 泄露时立即在控制台撤销并重烧；
- 不在聊天、截图、文档中暴露 Key；
- 保留上一版可用固件与配置备份。

## 6. 常见错误

| 现象 | 可能原因 |
|---|---|
| 401/403 | Key 无效、被撤销、额度耗尽 |
| 429 | 限流/并发超限 |
| 400 | 参数或音频格式错误 |
| DNS 202 | 路由器 DNS 不可用 |
| 上传 60 s | Wi-Fi 省电/信号差 |
| TTS 200 但无音频 | 响应截断或 Content-Type 异常 |

## 7. 安全

- 公开 GitHub 不含真实 Key；
- 公开固件必须用空 Key 构建；
- 当前无 NVS 加密，设备丢失视为 Key 泄露；
- 建议后续启用 NVS Encryption / Flash Encryption。
