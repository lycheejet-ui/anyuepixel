@echo off
setlocal
set PORT=%1
if "%PORT%"=="" (
  echo 用法: flash_windows.bat COM3
  echo 先在设备管理器确认 COM 口
  exit /b 1
)
python -m esptool version >nul 2>&1
if errorlevel 1 (
  echo 未找到 esptool，请先执行: python -m pip install --upgrade esptool
  exit /b 1
)
python -m esptool --chip esp32s3 -p %PORT% -b 460800 --before default-reset --after hard-reset write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m 0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 anyue_pixel_buddy.bin
if errorlevel 1 (
  echo.
  echo 刷机失败。检查 COM 口、数据线，或按住 BOOT 再点 RESET 进入下载模式。
)
pause
