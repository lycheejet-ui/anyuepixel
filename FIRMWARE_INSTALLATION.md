# 硬件采购与固件烧录指南

本指南面向第一次接触 ESP32 的安粤同事。按顺序做即可，不要跳步。

---

## 1. 确认硬件

目标硬件只有一种：

**Waveshare ESP32-S3-Touch-AMOLED-2.16**

- ESP32-S3R8，8 MB PSRAM
- 16 MB Flash
- 2.16 英寸 480×480 AMOLED（CO5300）
- ES8311 + ES7210 音频
- QMI8658 IMU

采购时确认商品名包含 `ESP32-S3` 和 `2.16`，不要买成其他芯片或其他屏幕尺寸。

需要准备：

- 开发板 ×1
- **支持数据传输的 USB-C 线**（很多线只能充电，这是最常见的坑）
- 2.4 GHz Wi-Fi
- 可选：3.7 V 锂电池

---

## 2. 电脑需要装什么

### 2.1 必装：Python 3 + esptool

**macOS**

```bash
python3 --version          # 需要 3.9 或更高
python3 -m pip install --upgrade esptool
python3 -m esptool version # 应显示 v5.x
```

如果提示 `externally-managed-environment`：

```bash
python3 -m pip install --user --upgrade esptool
```

**Windows**

1. 从 https://www.python.org/downloads/ 安装 Python 3.11+；
2. 安装时勾选 **Add Python to PATH**；
3. 打开 PowerShell：

```powershell
python -m pip install --upgrade esptool
python -m esptool version
```

### 2.2 可选：ESP-IDF

只有需要自己编译固件时才装 ESP-IDF v6.0.2。**烧录现成固件不需要 ESP-IDF。**

### 2.3 USB 驱动

- 板子使用原生 USB（`/dev/cu.usbmodem*` 或 Windows 的 `COMx`）：通常免驱；
- 如果设备管理器出现未知串口，安装 CP210x 或 CH34x 驱动；
- macOS 不需要额外驱动。

---

## 3. 下载固件

从 GitHub Releases 下载 **`v0.1.1-test`** 的以下文件：

```
anyue_pixel_buddy.bin
bootloader.bin
partition-table.bin
flash_args
SHA256SUMS.txt
flash_macos.sh
flash_windows.bat
manifest.json
```

校验（macOS）：

```bash
shasum -a 256 -c SHA256SUMS.txt
```

Windows 可用 PowerShell：

```powershell
Get-FileHash .\anyue_pixel_buddy.bin -Algorithm SHA256
```

与 `SHA256SUMS.txt` 对比。

> 客户公开版是**空 API Key**。第一次开机后必须进入「设置 → API 设置」填写五项 Key，否则天气/股票/语音不可用。

---

## 4. 找到串口（不要猜）

### macOS

```bash
ls /dev/cu.*
```

常见结果：

```
/dev/cu.usbmodem1101     ← ESP32-S3 原生 USB，通常是这个
/dev/cu.usbmodem101      ← 也可能是，但每台机器编号不同
/dev/cu.wchusbserial...  ← USB 转串口
```

再确认系统识别到板子：

```bash
system_profiler SPUSBDataType | grep -i -A 8 "esp\|serial\|cp210\|ch34"
```

### Windows

1. 右键“开始” → 设备管理器；
2. 展开“端口 (COM 和 LPT)”；
3. 看到 `USB 串行设备 (COMx)` 或 `Silicon Labs CP210x (COMx)`；
4. 记住 `COMx`。

### 常见错误

- 直接用教程里的 `/dev/cu.usbmodem101`，但你的机器是 `1101`；
- 串口被 `idf.py monitor`、Arduino、串口助手占用 → 关闭这些程序；
- 只看到 `Bluetooth-Incoming-Port` → 板子没连上。

---

## 5. 进入刷机模式

ESP32-S3 一般可以直接刷；如果提示连接失败，手动进入下载模式：

1. 按住板子上的 **BOOT** 键不松；
2. 按一下 **RESET** 键；
3. 松开 **BOOT**；
4. 此时再执行刷机命令。

或者：

1. 按住 **BOOT**；
2. 把 USB-C 插入电脑；
3. 松开 **BOOT**。

刷机完成后按一下 **RESET**，或拔插 USB，退出下载模式。

---

## 6. 烧录

### 6.1 macOS（推荐脚本）

```bash
cd 解压后的目录
chmod +x flash_macos.sh
./flash_macos.sh /dev/cu.usbmodem1101
```

脚本会使用电脑上的 `esptool`；如果找不到，会尝试 ESP-IDF 自带的 esptool。

### 6.2 macOS（手动命令）

esptool v5：

```bash
python3 -m esptool --chip esp32s3 -p /dev/cu.usbmodem1101 -b 460800 \
  --before default-reset --after hard-reset \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x0 bootloader.bin \
  0x8000 partition-table.bin \
  0x10000 anyue_pixel_buddy.bin
```

esptool v4 把 `write-flash` 换成 `write_flash`，其余相同。

### 6.3 Windows

```powershell
cd 解压后的目录
.\flash_windows.bat COM3
```

或手动：

```powershell
python -m esptool --chip esp32s3 -p COM3 -b 460800 `
  --before default-reset --after hard-reset `
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m `
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 anyue_pixel_buddy.bin
```

### 6.4 地址说明

```
0x0      bootloader.bin
0x8000   partition-table.bin
0x10000  anyue_pixel_buddy.bin
```

地址来自本次构建的 `flash_args`，不要凭记忆改。

### 6.5 不要整片擦除

不要执行 `erase-flash` / `erase_flash`。整片擦除会清掉：

- Wi-Fi 凭据；
- API 配置；
- 亮度、音量、城市等设置。

只有板子完全无法识别、且确认要恢复出厂时才考虑擦除。

---

## 7. 刷完如何重启

- 脚本带 `--after hard-reset`，通常会自动重启；
- 没有自动重启：拔掉 USB 再插，或按一下 **RESET**；
- 第一次开机需要 10–20 秒，屏幕先黑、再出现开机动画，不要急着断电；
- 如果一直黑屏，按 RESET 一次，再看串口日志。

---

## 8. 第一次开机配置

1. 首页上滑 → 设置；
2. 无线网络 → 连接 2.4 GHz Wi-Fi（不支持 5 GHz）；
3. 天气城市 → 选择城市；
4. **API 设置**：
   - 手机连 `ANYUE-Setup-XXXX`；
   - 浏览器打开 `http://192.168.4.1`；
   - 填天气、股票、ASR、Chat、TTS 五项 Key；
   - 每项点“测试并保存”；
5. 返回首页，测试天气、股票、语音。

---

## 9. 验收清单

- [ ] 开机动画正常
- [ ] 屏幕无花屏/坏点
- [ ] 触摸正常
- [ ] Wi-Fi 连接
- [ ] 天气与 AQI
- [ ] 股票行情
- [ ] 设置 → 股票代码，输入 6 位代码能刷新
- [ ] 日历与时钟
- [ ] 语音按住说话、播报
- [ ] 音量、静音
- [ ] 息屏与唤醒
- [ ] API 设置热点能打开、能保存

---

## 10. 常见问题（Lesson Learned）

### 10.1 `Could not open /dev/cu.usbmodem101`

**原因**：端口号不对，或板子没连上。

**处理**：

```bash
ls /dev/cu.*
```

用实际出现的 `usbmodem1101` / `usbmodem101`。不要照抄教程。

### 10.2 `No module named esptool`

**原因**：用了系统 Python，esptool 装在另一个 Python 环境。

**处理**：

```bash
python3 -m pip install --upgrade esptool
python3 -m esptool version
```

如果装过 ESP-IDF，也可以直接用：

```
~/.espressif/tools/python/v6.0.2/venv/bin/esptool
```

### 10.3 `write_flash: invalid choice`

**原因**：esptool v5 把命令改成了 `write-flash`。

**处理**：v5 用 `write-flash`，v4 用 `write_flash`。

### 10.4 `port is busy`

**原因**：串口监视器/其他工具占用。

**处理**：关闭 `idf.py monitor`、Arduino 串口、串口助手，再刷。

### 10.5 刷完黑屏 / 反复重启

先看串口日志：

```bash
python3 -m serial.tools.miniterm /dev/cu.usbmodem1101 115200
```

退出：`Ctrl + ]`。

重点看：

- `invalid header` → bootloader/地址不对；
- `partition` → 分区表没刷或地址不对；
- `stack overflow` → 固件问题，换最新 Release；
- 完全没有输出 → 供电/线/板子问题。

### 10.6 `Checksum mismatch between flashed and built applications`

这是 ESP-IDF 的提示：你电脑上的 build 目录与板子里的固件不是同一次构建。**只要设备能正常启动，不影响使用。** 想消除就重新执行一次完整刷机。

### 10.7 刷完没有 API / 语音提示未配置

公开 Release 是空 Key 构建，必须走「设置 → API 设置」填写。开发用的内部构建才可能预置 Key。

### 10.8 Wi-Fi 连不上

- 只支持 2.4 GHz；
- 路由器不要开 AP 隔离；
- 密码不要含特殊字符导致输入困难；
- 离路由器近一点再试。

### 10.9 触摸/显示异常

- 确认买的是 2.16 寸 AMOLED 版本；
- 不要刷其他板子的固件；
- 断电重启一次。

---

## 11. 发布包里的脚本说明

| 文件 | 用途 |
|---|---|
| `flash_macos.sh` | macOS 一键刷机，参数是串口路径 |
| `flash_windows.bat` | Windows 一键刷机，参数是 COM 口 |
| `flash_args` | 本次构建的真实地址与参数 |
| `manifest.json` | 版本、板型、烧录地址 |
| `SHA256SUMS.txt` | 固件完整性校验 |
| `RELEASE_NOTES.md` | 版本说明与已知限制 |

脚本只是把上面的 `esptool` 命令封装起来，没有隐藏操作。
