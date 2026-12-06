#!/bin/bash
set -e
PORT="${1:-/dev/cu.usbmodem101}"
python3 -m esptool --chip esp32s3 -p "$PORT" -b 460800 \
  --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_size 16MB --flash_freq 80m \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 anyue_pixel_buddy.bin
