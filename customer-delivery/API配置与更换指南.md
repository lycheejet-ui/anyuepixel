# API 配置与更换指南

## 当前能力（重要）

本版本**不支持**在设备上直接更换 API Key，也没有 API 管理页面。

更换 Key 目前必须由开发人员：

1. 修改 `main/services/*_secrets.h`；
2. 重新编译；
3. 重新烧录。

因此“客户自行换 Key、无需重编译”的目标尚未实现。

## 当前 API

| 服务 | Provider |
|---|---|
| 天气 | ShowAPI |
| 股票 | DataBull |
| ASR/Chat/TTS | DeepSeek |

## 后续计划

设备端 API 管理（临时热点 + 手机配置页 + 测试 + 回滚）尚未开发。完成前请勿按“可自行更换”对外承诺。
