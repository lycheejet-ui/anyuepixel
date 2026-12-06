# v0.1.1-test — 客户测试版

硬件：ESP32-S3-Touch-AMOLED-2.16（16 MB Flash / 8 MB PSRAM）

## 重要

- 空 API Key 构建，不含任何真实密钥。
- 首次使用：设置 → API 设置 → 手机连热点 → `192.168.4.1` → 填五项 Key。
- 本版修复：主任务栈溢出导致的开机重启；语音取消后的资源回收；API 门户鉴权与输入过滤；股票代码 6 位输入。

## 刷机

先看 `FLASH_GUIDE.md`。macOS：`./flash_macos.sh /dev/cu.usbmodem1101`；Windows：`flash_windows.bat COM3`。

## 已知限制

- API 配置功能待实机验证；
- NVS 未加密；
- API 测试同步执行，最长约 20 秒；
- 粤语 TTS 发音不合格。
