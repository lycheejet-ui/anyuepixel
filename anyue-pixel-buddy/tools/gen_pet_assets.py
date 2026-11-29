#!/usr/bin/env python3
"""从 xiaoyue_pack 生成 LVGL 宠物精灵资源。

输出：
  main/ui/assets/xiaoyue_sheet.bin   ARGB8888 精灵表（经 CMake EMBED_FILES 嵌入 flash）
  main/ui/assets/pet_anim_data.h     类型、动画枚举与外部声明
  main/ui/assets/pet_anim_data.c     帧序列表与查找函数

为什么用二进制 + EMBED_FILES：
  384×336 的 ARGB8888 精灵表约 504 KB，若展开成 C 数组会生成 3 MB 以上的源文件，
  编译慢且污染仓库。EMBED_FILES 直接把原始字节放进 flash，运行期用
  lv_image_dsc_t 指向它即可。

为什么用 ARGB8888：
  素材有 49 种颜色与 5 级 alpha。LVGL 9.6 的 SW 混合路径明确支持 ARGB8888；
  I8 索引色未被绘制管线处理，RGB565A8 虽支持但为平面式布局，易出错。
  精灵表位于 flash（只读），不占用 RAM。

用法：
    python3 tools/gen_pet_assets.py
"""

from __future__ import annotations

import json
import os
import sys

from PIL import Image
import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
SRC_REPO = os.path.abspath(os.path.join(_HERE, "..", ".."))
PACK_DIR = os.path.join(SRC_REPO, "xiaoyue_pack")
SHEET_PNG = os.path.join(PACK_DIR, "spritesheet_native_48.png")
SHEET_JSON = os.path.join(PACK_DIR, "spritesheet.json")
OUT_DIR = os.path.abspath(os.path.join(_HERE, "..", "main", "ui", "assets"))

CELL = 48
COLS = 8

# 循环播放的动画；其余播放一次后停在末帧
LOOPING = {
    "idle": True,
    "blink": False,
    "walk": True,
    "scan": True,
    "happy": False,
    "curious": True,
    "surprised": False,
    "sleepy": True,
    "wake-up": False,
    "low-battery": True,
    "found": False,
    "route": False,
    "done": False,
}


def c_ident(name: str) -> str:
    return name.replace("-", "_").replace(" ", "_")


def emit_header(path: str, w: int, h: int, frame_count: int, order: list[str]) -> None:
    lines = [
        "#pragma once",
        "",
        "/*",
        " * 本文件由 tools/gen_pet_assets.py 自动生成，请勿手工修改。",
        " * 帧坐标与时长来自 xiaoyue_pack/spritesheet.json。",
        " */",
        "",
        "#include <stdbool.h>",
        "#include <stdint.h>",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        f"#define PET_SHEET_W     {w}",
        f"#define PET_SHEET_H     {h}",
        f"#define PET_CELL        {CELL}",
        f"#define PET_COLS        {COLS}",
        f"#define PET_FRAME_COUNT {frame_count}",
        "",
        "/* 精灵表单元索引与停留时长（ms） */",
        "typedef struct {",
        "    uint8_t cell;",
        "    uint16_t ms;",
        "} pet_anim_step_t;",
        "",
        "typedef enum {",
    ]
    for i, name in enumerate(order):
        lines.append(f"    PET_ANIM_{c_ident(name).upper()} = {i},")
    lines += [
        "    PET_ANIM_COUNT",
        "} pet_anim_id_t;",
        "",
        "typedef struct {",
        "    const char *name;",
        "    const pet_anim_step_t *steps;",
        "    uint16_t count;",
        "    bool loop;",
        "} pet_anim_def_t;",
        "",
        "extern const pet_anim_def_t pet_anims[PET_ANIM_COUNT];",
        "",
        "/* 按名称查找动画，找不到返回 -1 */",
        "int pet_anim_find(const char *name);",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def emit_source(path: str, order: list[str], anims: dict, cell_of: dict) -> None:
    lines = [
        '#include "pet_anim_data.h"',
        "",
        "#include <stddef.h>",
        "",
    ]

    for name in order:
        var = f"s_anim_{c_ident(name)}"
        body = ", ".join(
            f"{{{cell_of[s['frame']]}, {s['ms']}}}" for s in anims[name]
        )
        lines.append(f"static const pet_anim_step_t {var}[] = {{ {body} }};")
    lines.append("")

    lines.append("const pet_anim_def_t pet_anims[PET_ANIM_COUNT] = {")
    for name in order:
        var = f"s_anim_{c_ident(name)}"
        loop = "true" if LOOPING.get(name, False) else "false"
        lines.append(
            f'    [PET_ANIM_{c_ident(name).upper()}] = '
            f'{{ "{name}", {var}, {len(anims[name])}, {loop} }},'
        )
    lines += [
        "};",
        "",
        "int pet_anim_find(const char *name)",
        "{",
        "    if (name == NULL) {",
        "        return -1;",
        "    }",
        "    for (int i = 0; i < PET_ANIM_COUNT; i++) {",
        "        const char *a = pet_anims[i].name;",
        "        const char *b = name;",
        "        while (*a != '\\0' && *a == *b) { a++; b++; }",
        "        if (*a == '\\0' && *b == '\\0') {",
        "            return i;",
        "        }",
        "    }",
        "    return -1;",
        "}",
        "",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main() -> int:
    for path in (SHEET_PNG, SHEET_JSON):
        if not os.path.exists(path):
            print(f"缺少素材: {path}", file=sys.stderr)
            return 1

    im = Image.open(SHEET_PNG).convert("RGBA")
    arr = np.array(im, dtype=np.uint8)
    h, w = arr.shape[0], arr.shape[1]

    if w % CELL != 0 or h % CELL != 0:
        print(f"精灵表尺寸 {w}x{h} 不是 {CELL} 的整数倍", file=sys.stderr)
        return 2

    # RGBA -> ARGB8888（LVGL lv_color32_t 内存顺序为 B,G,R,A）
    argb = np.empty_like(arr)
    argb[:, :, 0] = arr[:, :, 2]   # B
    argb[:, :, 1] = arr[:, :, 1]   # G
    argb[:, :, 2] = arr[:, :, 0]   # R
    argb[:, :, 3] = arr[:, :, 3]   # A

    os.makedirs(OUT_DIR, exist_ok=True)
    bin_path = os.path.join(OUT_DIR, "xiaoyue_sheet.bin")
    argb.tofile(bin_path)

    meta = json.load(open(SHEET_JSON, encoding="utf-8"))
    frames = meta["frames"]
    anims = meta["animations"]

    cell_of = {}
    for name, box in frames.items():
        cx = box["x"] // CELL
        cy = box["y"] // CELL
        if cx >= COLS:
            print(f"帧 {name} 超出精灵表列数", file=sys.stderr)
            return 3
        cell_of[name] = cy * COLS + cx

    if len(set(cell_of.values())) != len(cell_of):
        print("存在重复的单元索引，帧坐标有误", file=sys.stderr)
        return 4

    order = list(anims.keys())

    hdr_path = os.path.join(OUT_DIR, "pet_anim_data.h")
    src_path = os.path.join(OUT_DIR, "pet_anim_data.c")
    emit_header(hdr_path, w, h, len(cell_of), order)
    emit_source(src_path, order, anims, cell_of)

    print(f"  精灵表  {w}x{h}  ARGB8888  {os.path.getsize(bin_path)} 字节")
    print(f"  帧数    {len(cell_of)}")
    print(f"  动画    {len(order)} 组: {', '.join(order)}")
    print(f"  输出    {bin_path}")
    print(f"          {hdr_path}")
    print(f"          {src_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
