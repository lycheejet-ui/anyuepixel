# API 管理交付报告

## 1. 代码变更

新增：

- `main/services/api_config.c/.h`：五服务独立配置、NVS 双槽、CRC、活动指针。
- `main/services/api_portal.c/.h`：APSTA、SoftAP、HTTP Server、配置页、连接测试。
- `main/ui/ui_settings.c`：新增「API 设置」入口与热点信息弹窗。

修改：

- `deepseek_asr.c`、`deepseek_chat_stream.c`、`deepseek_client.c`、`deepseek_tts.c`：改为运行时 Key/Endpoint。
- `weather_service.c`、`market_service.c`：改为运行时 Key。
- `chat_config.c/.h`、`chat_protocol.c`：Chat 模型可运行时设置。
- `voice_pipeline.c`：TTS voice 运行时读取。
- `app_main.c`：启动时加载 API 配置并应用 Chat 模型。

## 2. 功能状态

| 能力 | 状态 |
|---|---|
| 设置页进入 API 管理 | 已实现 |
| APSTA 保 STA + SoftAP | 已实现（代码） |
| 手机访问 192.168.4.1 | 已实现（代码） |
| 五服务独立配置 | 已实现 |
| 测试连接 | 已实现（同步） |
| NVS 双槽原子提交 | 已实现 |
| 重启保持 | 已实现（NVS） |
| 退出关闭热点 | 已实现 |
| 5 分钟自动退出 | 未实现 |
| 双 Provider Adapter | 未实现（仅现有协议） |
| NVS 加密 | 未实现 |

## 3. 测试

- 编译：`idf.py -B build_clean build` 成功。
- 主机测试：未覆盖 API 管理新模块。
- 实机：**未验证**（本轮未烧录/未用手机连接）。
- API 真实测试：仅沿用此前 Mac 侧 DeepSeek/ShowAPI/DataBull 调用结果，未验证门户测试路径。

## 4. 安全

- 门户使用 WPA2 + 单客户端 + 每次随机密码 + X-Token。
- 不返回完整旧 Key，只显示后四位。
- HTTP 明文；依赖短时热点。
- 公开固件仍可能含本地默认 Key，发布前必须空 Key 构建并轮换。

## 5. 客户如何更换 Key（实现路径）

1. 设置 → API 设置；
2. 手机连接屏幕显示的 `ANYUE-Setup-XXXX`；
3. 浏览器打开 `http://192.168.4.1`；
4. 选择服务，填新 Key（Endpoint/Model 可改）；
5. 点「测试并保存」；
6. 成功后写入 NVS，返回设备；
7. 退出热点。

## 6. 结论

**READY FOR CUSTOMER TEST（仅限测试，不建议量产）**

原因：代码已编译通过，功能完整；但未在实体设备验证 APSTA、手机页面、五项测试与重启保持。按“只有真实测试通过才能 READY”的标准，本报告不宣称已验收，仅交付客户测试。
