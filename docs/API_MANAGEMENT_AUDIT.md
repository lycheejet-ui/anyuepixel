# API 管理功能审计（API_MANAGEMENT_AUDIT）

## 1. 硬件与基础

- ESP32-S3-Touch-AMOLED-2.16，ESP-IDF v6.0.2，LVGL 9.x，BSP 2.0.1
- Wi-Fi 由 `wifi_manager` 以 STA 模式初始化；`esp_netif_create_default_wifi_sta()`
- 分区表未启用 NVS 加密；密钥当前为编译期头文件

## 2. 现有 API 来源

| 服务 | 读取点 | 认证 |
|---|---|---|
| 天气 | `weather_service.c` → `SHOWAPI_APP_KEY` | query `appKey` |
| 股票 | `market_service.c` → `DATABULL_API_TOKEN` | Bearer |
| ASR | `deepseek_asr.c` → `DEEPSEEK_API_KEY` | Bearer |
| Chat | `deepseek_chat_stream.c` / `deepseek_client.c` | Bearer |
| TTS | `deepseek_tts.c` | Bearer |

## 3. 本次接入点

- 新增 `api_config.c/h`：五服务独立配置、NVS 双槽（A/B）+ 活动指针、CRC 校验。
- 新增 `api_portal.c/h`：APSTA、SoftAP、HTTP Server、配置页、同步测试。
- 五个客户端改为运行时读取 `api_config_get()`。
- 设置页新增「API 设置」入口，弹窗显示 SSID/PASS/URL 与退出。
- Chat 模型、TTS voice 在保存后即时应用；天气保存后触发刷新。

## 4. AP+STA 可行性

- 复用现有 Wi-Fi driver，不重复 `esp_wifi_init`。
- `esp_wifi_set_mode(WIFI_MODE_APSTA)` 保留 STA 连接。
- SoftAP 固定 `192.168.4.1`，WPA2，单客户端。
- HTTP Server 仅在配置模式启动；AP 网段与 STA 局域网无路由，实际只从 AP 侧可达。

## 5. 风险

1. 未启用 NVS 加密，物理读取可获取 Key。
2. HTTP 为明文，安全依赖短时 AP + WPA2 + 单客户端 + Token。
3. 无 5 分钟自动退出（当前需手动退出）。
4. Provider 仅支持现有实现；Endpoint 可改但协议必须兼容。
5. 测试为同步执行，HTTP handler 会阻塞至多 20 秒。
6. ASR 测试用 0.3 秒静音 WAV，只验证鉴权/协议，不验证识别质量，且可能产生费用。
7. 公开固件仍会嵌入本地 `*_secrets.h` 的默认 Key；发布前必须空 Key 构建。
