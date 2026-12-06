#!/bin/bash
set -e
PORT="${1:-}"
if [ -z "$PORT" ]; then
  echo "用法: ./flash_macos.sh /dev/cu.usbmodemXXXX"
  echo "先执行: ls /dev/cu.* 找到实际串口"
  exit 1
fi

if command -v esptool >/dev/null 2>&1; then
  ESPTOOL=esptool
elif [ -x "$HOME/.espressif/tools/python/v6.0.2/venv/bin/esptool" ]; then
  ESPTOOL="$HOME/.espressif/tools/python/v6.0.2/venv/bin/esptool"
elif python3 -m esptool version >/dev/null 2>&1; then
  ESPTOOL="python3 -m esptool"
else
  echo "未找到 esptool。请执行: python3 -m pip install --upgrade esptool"
  exit 1
fi

VER=$($ESPTOOL version 2>/dev/null | head -1 || true)
case "$VER" in
  5.*) CMD=write-flash ;;
  *)   CMD=write_flash ;;
esac

echo "使用: $ESPTOOL ($VER), 命令: $CMD"
$ESPTOOL --chip esp32s3 -p "$PORT" -b 460800 \
  --before default-reset --after hard-reset \
  "$CMD" --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 anyue_pixel_buddy.bin
