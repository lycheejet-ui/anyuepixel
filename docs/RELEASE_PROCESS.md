# 发布流程（RELEASE_PROCESS）

## 1. 版本号

沿用现有 `vX.Y.Z`，固件 `PROJECT_VER` 与 Git Tag 一致。

## 2. 发布前检查

```bash
git status
git branch --show-current
./tests/host/run_tests.sh
idf.py -B build_clean build
```

确认：

- 目标为 `esp32s3`；
- 未提交任何 `*_secrets.h`；
- 固件内不含真实 Key（用空 Key 构建公开版）；
- 功能在实机验证。

## 3. 生成发布包

```bash
cd anyue-pixel-buddy
idf.py -B build_clean build
shasum -a 256 build_clean/anyue_pixel_buddy.bin > SHA256SUMS.txt
```

发布包至少包含：

```
anyue_pixel_buddy.bin
bootloader/bootloader.bin
partition_table/partition-table.bin
flash_args
SHA256SUMS.txt
manifest.json
flash_macos.sh
flash_windows.bat
RELEASE_NOTES.md
```

烧录地址必须取自 `build_clean/flash_args`，不得猜测。

## 4. 打 Tag

```bash
git tag -a vX.Y.Z -m "ANYUE Pixel Buddy vX.Y.Z"
git push origin vX.Y.Z
```

## 5. GitHub Release

```bash
gh release create vX.Y.Z \
  --title "vX.Y.Z" \
  --notes-file RELEASE_NOTES.md \
  build_clean/anyue_pixel_buddy.bin \
  SHA256SUMS.txt
```

## 6. 回滚

- 保留上一版 bin 与 SHA256；
- 出问题时发布 `vX.Y.(Z+1)` 修复，不删除旧 Release；
- 不使用 force push。

## 7. 密钥隔离

- 公开源码：仅示例头文件；
- 公开固件：空 Key 构建；
- 客户配置：私下交付，不进 Git；
- 开发者 Key：仅本地。
