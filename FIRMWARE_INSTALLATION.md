# 硬件采购与固件烧录指南

## 0. 重要：硬件型号

本固件实际目标是 **ESP32-S3-Touch-AMOLED-2.16**：

- ESP32-S3R8，8 MB PSRAM
- 16 MB Flash
- 2.16 英寸 480×480 AMOLED（CO5300）
- ES8311 + ES7210 音频
- QMI8658 IMU

型号已确认：**ESP32-S3-Touch-AMOLED-2.16**。请按此型号采购，不要购买其他芯片版本。

## 1. 采购清单

- Waveshare ESP32-S3-Touch-AMOLED-2.16 开发板 ×1
- USB-C 数据线（支持数据传输）
- 2.4 GHz Wi-Fi 网络
- 可选：3.7 V 锂聚合物电池（板载充电管理）

官方资料：Waveshare 产品页与 Wiki（以厂家最新页面为准）。

## 2. 获取固件

客户测试版：https://github.com/lycheejet-ui/anyuepixel/releases/tag/v0.1.0-test

该版本为空 Key 构建，首次使用需在「设置 → API 设置」中填写五项服务 Key。

从 GitHub Releases 下载：

- `anyue_pixel_buddy.bin`
- `bootloader.bin`
- `partition-table.bin`
- `flash_args`
- `SHA256SUMS.txt`
- `manifest.json`

校验：

```bash
shasum -a 256 -c SHA256SUMS.txt
```

## 3. macOS 烧录

```bash
# 1. 安装 esptool
python3 -m pip install esptool

# 2. 查找串口
ls /dev/cu.usbmodem*

# 3. 烧录（地址以 flash_args 为准）
esptool.py -p /dev/cu.usbmodem101 -b 460800 \
  --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_size 16MB \
  0x0     bootloader.bin \
  0x8000  partition-table.bin \
  0x10000 anyue_pixel_buddy.bin
```

若无法进入下载模式：按住 BOOT 键再插 USB，松开后烧录。

## 4. Windows 烧录

1. 安装 CP210x/CH34x 驱动；
2. 下载 [Flash Download Tool](https://www.espressif.com/en/support/download/other-tools)；
3. 选择 ESP32-S3、DIO、16 MB；
4. 按 `flash_args` 填入地址与文件；
5. 选择 COM 口，点击 START。

或使用 `esptool.py` 同 macOS 命令，把串口换成 `COMx`。

## 5. 首次开机

1. 烧录完成后自动重启；
2. 进入首页，上滑打开设置；
3. 连接 2.4 GHz Wi-Fi；
4. 选择城市；
5. 等待天气/时间同步；
6. 进入语音页测试按住说话。

## 6. 注意

- 不建议整片擦除；擦除会丢失 Wi-Fi 与设置。
- 不要烧录非本型号固件。
- 公开固件不应包含任何真实 API Key。

## 7. 新机验收清单

- [ ] 开机动画
- [ ] 屏幕无坏点、触摸正常
- [ ] Wi-Fi 连接
- [ ] 天气与 AQI
- [ ] 股票行情
- [ ] 日历与时钟
- [ ] 语音 ASR/Chat/TTS
- [ ] 音量、静音
- [ ] 息屏与唤醒
- [ ] 左右滑动、设置上滑
