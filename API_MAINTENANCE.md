# API 配置与维护手册

## 1. 当前状态（重要）

截至本版本，**设备端没有 API 配置界面**，也不支持在设备上直接更换 Key。

当前更换 API Key 的唯一方式：

1. 修改本地密钥头文件；
2. 重新编译；
3. 重新烧录设备。

因此“客户无需开发人员、无需重编译即可换 Key”的目标**尚未实现**。本节先给出可执行的临时流程，再给出目标方案。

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

## 4. 目标方案（未实现）

计划中的设备端 API 管理：

1. 设置 → API 管理；
2. 设备开启临时热点，屏幕显示 SSID/密码/地址；
3. 手机连接后打开配置页；
4. 选择服务，输入新 Key / Endpoint / 模型；
5. 测试连接；
6. 成功后双份 NVS 原子提交；
7. 关闭热点，服务热重启。

需要新增：

- AP 模式与 HTTP Server；
- 配置页 HTML；
- 每服务独立 NVS 配置与版本；
- 连接测试接口；
- 失败回滚；
- 访问口令与超时退出。

在上述功能完成前，不能对外宣称“客户可自行换 Key”。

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
