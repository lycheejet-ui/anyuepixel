#!/usr/bin/env python3
"""从 assets/mascot/xiaoxiaxia 生成笑虾虾吉祥物压缩帧包与动画表。

输出：
  main/ui/assets/xiaoxiaxia_pack.bin       320x320 RGB565（#0B1620 预乘）zlib 分帧资源包
  main/ui/assets/xiaoxiaxia_anim_data.h    类型定义、动画枚举与校验/解析 API 声明
  main/ui/assets/xiaoxiaxia_anim_data.c    动画帧序列表与纯 C 资源包解析实现

用法：
    python3 tools/gen_xiaoxiaxia_assets.py
"""

from __future__ import annotations

import os
import struct
import zlib

import numpy as np
from PIL import Image

_HERE = os.path.dirname(os.path.abspath(__file__))
PROJ_ROOT = os.path.abspath(os.path.join(_HERE, ".."))
REPO_ROOT = os.path.abspath(os.path.join(PROJ_ROOT, ".."))
SRC_DIR = os.path.join(REPO_ROOT, "assets", "mascot", "xiaoxiaxia")
OUT_DIR = os.path.join(PROJ_ROOT, "main", "ui", "assets")

PACK_MAGIC = b"XXXP"
PACK_VERSION = 1
FRAME_W = 320
FRAME_H = 320
FRAME_BYTES = FRAME_W * FRAME_H * 2
BG_RGB = (0x0B, 0x16, 0x20)
BG_RGB888 = (BG_RGB[0] << 16) | (BG_RGB[1] << 8) | BG_RGB[2]

# 22 张源图按固定索引排列（0..21）
FRAME_FILES = [
    ("base_front", "style_guide/base_front_1024.png"),          # 0
    ("base_3quarter", "style_guide/base_3quarter_1024.png"),    # 1
    ("happy_01", "animation/happy/happy_01.png"),               # 2
    ("happy_02", "animation/happy/happy_02.png"),               # 3
    ("happy_03", "animation/happy/happy_03.png"),               # 4
    ("happy_04", "animation/happy/happy_04.png"),               # 5
    ("curious_01", "animation/curious/curious_01.png"),         # 6
    ("curious_02", "animation/curious/curious_02.png"),         # 7
    ("curious_03", "animation/curious/curious_03.png"),         # 8
    ("surprised_01", "animation/surprised/surprised_01.png"),   # 9
    ("surprised_02", "animation/surprised/surprised_02.png"),   # 10
    ("surprised_03", "animation/surprised/surprised_03.png"),   # 11
    ("sleepy_01", "animation/sleepy/sleepy_01.png"),            # 12
    ("sleepy_02", "animation/sleepy/sleepy_02.png"),            # 13
    ("sleepy_03", "animation/sleepy/sleepy_03.png"),            # 14
    ("wake_up_01", "animation/wake-up/wake-up_01.png"),         # 15
    ("wake_up_02", "animation/wake-up/wake-up_02.png"),         # 16
    ("wake_up_03", "animation/wake-up/wake-up_03.png"),         # 17
    ("wake_up_04", "animation/wake-up/wake-up_04.png"),         # 18
    ("low_battery_01", "animation/low-battery/low-battery_01.png"),  # 19
    ("low_battery_02", "animation/low-battery/low-battery_02.png"),  # 20
    ("low_battery_03", "animation/low-battery/low-battery_03.png"),  # 21
]

# 与 mascot_state_t / xiaoxiaxia_anim_id_t 严格 1:1 对齐
ANIM_DEFS = [
    ("IDLE", "idle", True, [(0, 1800), (1, 1100), (0, 1500), (2, 650)]),
    ("BLINK", "blink", False, [(0, 220), (6, 420), (1, 420), (0, 260)]),
    ("HAPPY", "happy", True, [(2, 240), (3, 240), (4, 280), (5, 240)]),
    ("CURIOUS", "curious", True, [(6, 360), (7, 420), (8, 380)]),
    ("SURPRISED", "surprised", False, [(9, 200), (10, 320), (11, 450), (10, 260)]),
    ("SLEEPY", "sleepy", True, [(12, 700), (13, 820), (14, 760)]),
    ("WAKE_UP", "wake-up", False, [(15, 380), (16, 460), (17, 460), (18, 520)]),
    ("LOW_BATTERY", "low-battery", True, [(19, 640), (20, 720), (21, 640)]),
]


def encode_frame_rgb565_zlib(png_path: str) -> bytes:
    if not os.path.isfile(png_path):
        raise FileNotFoundError(f"缺少笑虾虾素材 PNG: {png_path}")

    with Image.open(png_path) as im:
        rgba = im.convert("RGBA")
        if rgba.size != (FRAME_W, FRAME_H):
            rgba = rgba.resize((FRAME_W, FRAME_H), Image.Resampling.LANCZOS)

        arr = np.asarray(rgba, dtype=np.uint16)  # H x W x 4 (R, G, B, A)
        a = arr[:, :, 3:4]
        inv = 255 - a
        bg = np.array(BG_RGB, dtype=np.uint16).reshape((1, 1, 3))
        comp_rgb = (arr[:, :, :3] * a + bg * inv) // 255

        r = comp_rgb[:, :, 0]
        g = comp_rgb[:, :, 1]
        b = comp_rgb[:, :, 2]
        rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        raw = rgb565.astype("<u2").tobytes()
        assert len(raw) == FRAME_BYTES

    compressed = zlib.compress(raw, level=9)
    if zlib.decompress(compressed) != raw:
        raise AssertionError(f"zlib 往返校验失败: {png_path}")
    return compressed


def write_pack(out_path: str, compressed_frames: list[bytes]) -> int:
    frame_count = len(compressed_frames)
    header_size = 16
    dir_entry_size = 12
    data_offset = header_size + frame_count * dir_entry_size

    dir_bytes = bytearray()
    payload = bytearray()
    cursor = data_offset

    for comp in compressed_frames:
        comp_size = len(comp)
        dir_bytes += struct.pack("<III", cursor, comp_size, FRAME_BYTES)
        payload += comp
        pad = (-comp_size) & 3
        if pad:
            payload += b"\x00" * pad
        cursor += comp_size + pad

    header = struct.pack(
        "<4sHHHHI",
        PACK_MAGIC,
        PACK_VERSION,
        frame_count,
        FRAME_W,
        FRAME_H,
        BG_RGB888,
    )
    assert len(header) == header_size

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(header)
        f.write(dir_bytes)
        f.write(payload)

    return len(header) + len(dir_bytes) + len(payload)


def emit_header(path: str) -> None:
    lines = [
        "#pragma once",
        "",
        "/*",
        " * 本文件由 tools/gen_xiaoxiaxia_assets.py 自动生成，请勿手工修改。",
        " * 笑虾虾（Xiao Xia Xia）压缩帧包描述与纯 C 校验解析接口。",
        " */",
        "",
        "#include <stdbool.h>",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        f'#define XIAOXIAXIA_PACK_MAGIC0  0x{PACK_MAGIC[0]:02X}U',
        f'#define XIAOXIAXIA_PACK_MAGIC1  0x{PACK_MAGIC[1]:02X}U',
        f'#define XIAOXIAXIA_PACK_MAGIC2  0x{PACK_MAGIC[2]:02X}U',
        f'#define XIAOXIAXIA_PACK_MAGIC3  0x{PACK_MAGIC[3]:02X}U',
        f"#define XIAOXIAXIA_PACK_VERSION {PACK_VERSION}U",
        f"#define XIAOXIAXIA_PACK_HDR_SIZE 16U",
        f"#define XIAOXIAXIA_PACK_DIR_SIZE 12U",
        f"#define XIAOXIAXIA_FRAME_W      {FRAME_W}U",
        f"#define XIAOXIAXIA_FRAME_H      {FRAME_H}U",
        f"#define XIAOXIAXIA_FRAME_BYTES  {FRAME_BYTES}U",
        f"#define XIAOXIAXIA_FRAME_COUNT  {len(FRAME_FILES)}U",
        f"#define XIAOXIAXIA_BG_COLOR     0x{BG_RGB888:06X}U",
        "",
        "typedef struct {",
        "    uint16_t frame;",
        "    uint16_t ms;",
        "} xiaoxiaxia_anim_step_t;",
        "",
        "typedef enum {",
    ]
    for idx, (enum_suffix, _, _, _) in enumerate(ANIM_DEFS):
        lines.append(f"    XIAOXIAXIA_ANIM_{enum_suffix} = {idx},")
    lines += [
        f"    XIAOXIAXIA_ANIM_COUNT = {len(ANIM_DEFS)}",
        "} xiaoxiaxia_anim_id_t;",
        "",
        "typedef struct {",
        "    const char *name;",
        "    const xiaoxiaxia_anim_step_t *steps;",
        "    uint16_t count;",
        "    bool loop;",
        "} xiaoxiaxia_anim_def_t;",
        "",
        "typedef struct {",
        "    uint16_t version;",
        "    uint16_t frame_count;",
        "    uint16_t width;",
        "    uint16_t height;",
        "    uint32_t bg_rgb888;",
        "} xiaoxiaxia_pack_info_t;",
        "",
        "extern const xiaoxiaxia_anim_def_t xiaoxiaxia_anims[XIAOXIAXIA_ANIM_COUNT];",
        "",
        "const xiaoxiaxia_anim_def_t *xiaoxiaxia_anim_get(xiaoxiaxia_anim_id_t anim);",
        "bool xiaoxiaxia_pack_validate(const uint8_t *pack, size_t pack_size, xiaoxiaxia_pack_info_t *out_info);",
        "bool xiaoxiaxia_pack_get_frame(const uint8_t *pack, size_t pack_size,",
        "                               uint16_t frame_idx,",
        "                               const uint8_t **out_ptr,",
        "                               uint32_t *out_comp_size,",
        "                               uint32_t *out_raw_size);",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def emit_source(path: str) -> None:
    lines = [
        "/*",
        " * 本文件由 tools/gen_xiaoxiaxia_assets.py 自动生成，请勿手工修改。",
        " */",
        "",
        '#include "xiaoxiaxia_anim_data.h"',
        "",
        "#include <stddef.h>",
        "",
    ]

    for _, cname, _, steps in ANIM_DEFS:
        ident = cname.replace("-", "_")
        step_str = ", ".join(f"{{{frame}U, {ms}U}}" for frame, ms in steps)
        lines.append(f"static const xiaoxiaxia_anim_step_t s_steps_{ident}[] = {{ {step_str} }};")

    lines += [
        "",
        "const xiaoxiaxia_anim_def_t xiaoxiaxia_anims[XIAOXIAXIA_ANIM_COUNT] = {",
    ]
    for enum_suffix, cname, loop, steps in ANIM_DEFS:
        ident = cname.replace("-", "_")
        loop_lit = "true" if loop else "false"
        lines.append(
            f'    [XIAOXIAXIA_ANIM_{enum_suffix}] = {{ "{cname}", s_steps_{ident}, {len(steps)}U, {loop_lit} }},'
        )
    lines += [
        "};",
        "",
        "static uint16_t read_u16_le(const uint8_t *p)",
        "{",
        "    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));",
        "}",
        "",
        "static uint32_t read_u32_le(const uint8_t *p)",
        "{",
        "    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |",
        "           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);",
        "}",
        "",
        "const xiaoxiaxia_anim_def_t *xiaoxiaxia_anim_get(xiaoxiaxia_anim_id_t anim)",
        "{",
        "    if ((int)anim < 0 || anim >= XIAOXIAXIA_ANIM_COUNT) {",
        "        return &xiaoxiaxia_anims[XIAOXIAXIA_ANIM_IDLE];",
        "    }",
        "    return &xiaoxiaxia_anims[anim];",
        "}",
        "",
        "bool xiaoxiaxia_pack_validate(const uint8_t *pack, size_t pack_size, xiaoxiaxia_pack_info_t *out_info)",
        "{",
        "    if (pack == NULL || pack_size < XIAOXIAXIA_PACK_HDR_SIZE) {",
        "        return false;",
        "    }",
        "    if (pack[0] != XIAOXIAXIA_PACK_MAGIC0 || pack[1] != XIAOXIAXIA_PACK_MAGIC1 ||",
        "        pack[2] != XIAOXIAXIA_PACK_MAGIC2 || pack[3] != XIAOXIAXIA_PACK_MAGIC3) {",
        "        return false;",
        "    }",
        "    uint16_t version = read_u16_le(pack + 4);",
        "    uint16_t count = read_u16_le(pack + 6);",
        "    uint16_t w = read_u16_le(pack + 8);",
        "    uint16_t h = read_u16_le(pack + 10);",
        "    uint32_t bg = read_u32_le(pack + 12);",
        "    if (version != XIAOXIAXIA_PACK_VERSION || count != XIAOXIAXIA_FRAME_COUNT ||",
        "        w != XIAOXIAXIA_FRAME_W || h != XIAOXIAXIA_FRAME_H || bg != XIAOXIAXIA_BG_COLOR) {",
        "        return false;",
        "    }",
        "    size_t min_bytes = (size_t)XIAOXIAXIA_PACK_HDR_SIZE + (size_t)count * XIAOXIAXIA_PACK_DIR_SIZE;",
        "    if (pack_size < min_bytes) {",
        "        return false;",
        "    }",
        "    for (uint16_t i = 0; i < count; i++) {",
        "        const uint8_t *entry = pack + XIAOXIAXIA_PACK_HDR_SIZE + (size_t)i * XIAOXIAXIA_PACK_DIR_SIZE;",
        "        uint32_t offset = read_u32_le(entry);",
        "        uint32_t comp_size = read_u32_le(entry + 4);",
        "        uint32_t raw_size = read_u32_le(entry + 8);",
        "        if (comp_size == 0U || raw_size != XIAOXIAXIA_FRAME_BYTES) {",
        "            return false;",
        "        }",
        "        if ((size_t)offset < min_bytes || (size_t)offset > pack_size ||",
        "            (size_t)comp_size > (pack_size - (size_t)offset)) {",
        "            return false;",
        "        }",
        "    }",
        "    if (out_info != NULL) {",
        "        out_info->version = version;",
        "        out_info->frame_count = count;",
        "        out_info->width = w;",
        "        out_info->height = h;",
        "        out_info->bg_rgb888 = bg;",
        "    }",
        "    return true;",
        "}",
        "",
        "bool xiaoxiaxia_pack_get_frame(const uint8_t *pack, size_t pack_size,",
        "                               uint16_t frame_idx,",
        "                               const uint8_t **out_ptr,",
        "                               uint32_t *out_comp_size,",
        "                               uint32_t *out_raw_size)",
        "{",
        "    if (pack == NULL || frame_idx >= XIAOXIAXIA_FRAME_COUNT ||",
        "        pack_size < (size_t)XIAOXIAXIA_PACK_HDR_SIZE + (size_t)XIAOXIAXIA_FRAME_COUNT * XIAOXIAXIA_PACK_DIR_SIZE) {",
        "        return false;",
        "    }",
        "    const uint8_t *entry = pack + XIAOXIAXIA_PACK_HDR_SIZE + (size_t)frame_idx * XIAOXIAXIA_PACK_DIR_SIZE;",
        "    uint32_t offset = read_u32_le(entry);",
        "    uint32_t comp_size = read_u32_le(entry + 4);",
        "    uint32_t raw_size = read_u32_le(entry + 8);",
        "    if (comp_size == 0U || raw_size != XIAOXIAXIA_FRAME_BYTES ||",
        "        (size_t)offset > pack_size || (size_t)comp_size > (pack_size - (size_t)offset)) {",
        "        return false;",
        "    }",
        "    if (out_ptr != NULL) {",
        "        *out_ptr = pack + offset;",
        "    }",
        "    if (out_comp_size != NULL) {",
        "        *out_comp_size = comp_size;",
        "    }",
        "    if (out_raw_size != NULL) {",
        "        *out_raw_size = raw_size;",
        "    }",
        "    return true;",
        "}",
        "",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main() -> None:
    compressed_frames: list[bytes] = []
    for label, rel in FRAME_FILES:
        png_path = os.path.join(SRC_DIR, rel)
        comp = encode_frame_rgb565_zlib(png_path)
        compressed_frames.append(comp)
        print(f"  [{len(compressed_frames) - 1:02d}] {label:16s} -> {len(comp):6d} B")

    pack_path = os.path.join(OUT_DIR, "xiaoxiaxia_pack.bin")
    hdr_path = os.path.join(OUT_DIR, "xiaoxiaxia_anim_data.h")
    src_path = os.path.join(OUT_DIR, "xiaoxiaxia_anim_data.c")

    total_bytes = write_pack(pack_path, compressed_frames)
    emit_header(hdr_path)
    emit_source(src_path)

    print(
        f"生成完成: {pack_path} ({total_bytes} B / {total_bytes / 1024:.1f} KB, "
        f"{len(compressed_frames)} 帧 {FRAME_W}x{FRAME_H} RGB565+zlib9)"
    )


if __name__ == "__main__":
    main()
