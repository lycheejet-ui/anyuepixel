# v0.1.0-test — 客户测试版

硬件：ESP32-S3-Touch-AMOLED-2.16（16 MB Flash / 8 MB PSRAM）

## 重要

- 本版为**空 Key 构建**，不包含任何真实 API Key。
- 首次使用需：设置 → API 设置 → 手机连热点 → 打开 192.168.4.1 → 填写五项服务 Key。
- API 配置功能尚未实机验证，请按客户指南测试并反馈。
- 粤语 TTS 发音不合格，语音统一普通话。

## 烧录

macOS：`./flash_macos.sh /dev/cu.usbmodem101`
Windows：`flash_windows.bat COM3`

地址：0x0 bootloader / 0x8000 partition / 0x10000 app。

## 已知限制

- 配置页为本地 HTTP，非 HTTPS。
- 无 5 分钟自动退出，用完请手动退出。
- ASR 测试会上传 0.3 s 静音，可能产生少量费用。
