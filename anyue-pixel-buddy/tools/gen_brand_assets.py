#!/usr/bin/env python3
"""从 logo_anim_pack 生成 LVGL A8 品牌动画资源。

设计要点：
- 只从原始 Logo 位图提取字形与红色弧线，不重绘、不换字体、不改比例、不改弧线。
- 输出 LV_COLOR_FORMAT_A8（1 字节/像素），运行时通过 image_recolor 上色，
  既保留原始字形与抗锯齿边缘，又能独立控制每个元素的透明度。
- 三个中文字按列投影自动切分，并记录各自在原图中的绝对坐标，
  运行时按原坐标摆放即可完整还原原始版式，不做任何重新排版。

用法：
    python3 tools/gen_brand_assets.py

输出：
    main/ui/assets/img_brand_logo.c
    main/ui/assets/img_brand_logo.h

退出码：0 成功；1 缺少素材；2 覆盖率自检失败（说明切分漏字）。
"""

from __future__ import annotations

import os
import sys

from PIL import Image
import numpy as np

# ---- 原始素材与输出路径 ----
_HERE = os.path.dirname(os.path.abspath(__file__))
SRC_REPO = os.path.abspath(os.path.join(_HERE, "..", ".."))
SRC_LOGO = os.path.join(
    SRC_REPO, "logo_anim_pack", "logo_layers", "logo_dark_transparent_480.png"
)
OUT_DIR = os.path.abspath(os.path.join(_HERE, "..", "main", "ui", "assets"))

# ---- 品牌色（取自原始 Logo 像素） ----
TEXT_RGB = (0xF0, 0xF5, 0xFA)   # 深色背景下的品牌白
ARC_RGB = (0xED, 0x00, 0x06)    # 原始红弧
BG_RGB = (0x0B, 0x16, 0x20)     # 深色舞台

# 判定“可见像素”的 alpha 阈值。低于此值的像素仅作抗锯齿尾迹，
# 不参与边界计算，但只要落在元素外框内仍会完整保留。
SIGNIFICANT_ALPHA = 16

# ---- 高光条 ----
GLINT_W, GLINT_H = 56, 150
GLINT_PEAK = 150  # 峰值 alpha，保持“细腻”而非刺眼

GLYPH_LABEL = {"yue": "悦", "xian": "先", "xing": "行"}


def load_layers():
    """返回 (alpha, text_mask, arc_mask)。"""
    im = Image.open(SRC_LOGO).convert("RGBA")
    arr = np.array(im)
    alpha = arr[:, :, 3]
    rgb = arr[:, :, :3].astype(int)
    r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]

    opaque = alpha > 0
    arc = opaque & (r > 120) & (r - g > 50) & (r - b > 50)
    text = opaque & ~arc
    return alpha, text, arc


def find_glyph_runs(text: np.ndarray, sig: np.ndarray) -> list[tuple[int, int]]:
    """按可见像素的列投影找出三段字形区间（右端为开区间）。"""
    col = (text & sig).sum(axis=0)
    empty = col == 0

    runs: list[tuple[int, int]] = []
    start = None
    for x, is_empty in enumerate(empty):
        if not is_empty and start is None:
            start = x
        elif is_empty and start is not None:
            runs.append((start, x))
            start = None
    if start is not None:
        runs.append((start, len(empty)))

    # 只保留不触及画布边缘的区间，按宽度取前三段再按位置排序
    inner = [r for r in runs if r[0] > 0 and r[1] < len(empty)]
    inner.sort(key=lambda t: -(t[1] - t[0]))
    if len(inner) < 3:
        raise RuntimeError(f"未找到三段字形区间，实际 {len(inner)} 段: {inner}")
    return sorted(inner[:3])


def tight_bbox(mask: np.ndarray, x0: int, x1: int) -> tuple[int, int, int, int]:
    sub = mask[:, x0:x1]
    ys, xs = np.where(sub)
    return x0 + int(xs.min()), int(ys.min()), x0 + int(xs.max()) + 1, int(ys.max()) + 1


def crop(alpha: np.ndarray, mask: np.ndarray, box) -> np.ndarray:
    x0, y0, x1, y1 = box
    out = alpha[y0:y1, x0:x1].copy()
    out[~mask[y0:y1, x0:x1]] = 0
    return out


def make_glint() -> np.ndarray:
    """柔和高光条：水平高斯衰减，垂直两端轻微收敛。"""
    xs = np.arange(GLINT_W, dtype=np.float32)
    center = (GLINT_W - 1) / 2.0
    sigma = GLINT_W / 5.0
    hprof = np.exp(-((xs - center) ** 2) / (2.0 * sigma ** 2))

    ys = np.arange(GLINT_H, dtype=np.float32)
    cy = (GLINT_H - 1) / 2.0
    vprof = 1.0 - 0.55 * np.abs(ys - cy) / cy

    prof = np.outer(vprof, hprof)
    return np.clip(prof * GLINT_PEAK, 0, 255).astype(np.uint8)


def emit(entries: dict, out_h: str, out_c: str) -> None:
    lines = [
        "#pragma once",
        "",
        "/*",
        " * 本文件由 tools/gen_brand_assets.py 自动生成，请勿手工修改。",
        " * 字形与红色弧线全部取自 logo_anim_pack 原始 Logo 位图，",
        " * 未重绘、未替换字体、未改变比例与弧线形状。",
        " */",
        "",
        '#include "lvgl.h"',
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
    ]
    for name, (w, h, _x, _y, _d, comment) in entries.items():
        lines += [
            f"/* {comment} */",
            f"extern const lv_image_dsc_t img_brand_{name};",
            f"#define IMG_BRAND_{name.upper()}_W {w}",
            f"#define IMG_BRAND_{name.upper()}_H {h}",
            "",
        ]

    lines.append("/* 各元素在原 Logo 480×480 画布中的绝对坐标，用于还原原始版式 */")
    for name, (_w, _h, x, y, _d, _c) in entries.items():
        if name == "glint":
            continue
        lines.append(f"#define BRAND_{name.upper()}_X  {x}")
        lines.append(f"#define BRAND_{name.upper()}_Y  {y}")

    lines += [
        "",
        "/* 品牌色（sRGB） */",
        f"#define BRAND_COLOR_TEXT  0x{TEXT_RGB[0]:02X}{TEXT_RGB[1]:02X}{TEXT_RGB[2]:02X}",
        f"#define BRAND_COLOR_ARC   0x{ARC_RGB[0]:02X}{ARC_RGB[1]:02X}{ARC_RGB[2]:02X}",
        f"#define BRAND_COLOR_BG    0x{BG_RGB[0]:02X}{BG_RGB[1]:02X}{BG_RGB[2]:02X}",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ]
    with open(out_h, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    body = [
        '#include "img_brand_logo.h"',
        "",
        "#ifndef LV_ATTRIBUTE_MEM_ALIGN",
        "#define LV_ATTRIBUTE_MEM_ALIGN",
        "#endif",
        "",
    ]
    for name, (w, h, _x, _y, data, comment) in entries.items():
        macro = f"LV_ATTRIBUTE_IMG_BRAND_{name.upper()}"
        body += [
            f"#ifndef {macro}",
            f"#define {macro}",
            f"#endif",
            "",
            f"/* {comment}  {w}x{h}  A8 */",
            f"static const LV_ATTRIBUTE_MEM_ALIGN {macro} uint8_t img_brand_{name}_map[] = {{",
        ]
        flat = data.reshape(-1)
        for i in range(0, len(flat), 16):
            body.append("    " + ", ".join(f"0x{v:02x}" for v in flat[i:i + 16]) + ",")
        body += [
            "};",
            "",
            f"const lv_image_dsc_t img_brand_{name} = {{",
            "    .header = {",
            "        .magic = LV_IMAGE_HEADER_MAGIC,",
            "        .cf = LV_COLOR_FORMAT_A8,",
            "        .flags = 0,",
            f"        .w = {w},",
            f"        .h = {h},",
            f"        .stride = {w},",
            "        .reserved_2 = 0,",
            "    },",
            f"    .data_size = sizeof(img_brand_{name}_map),",
            f"    .data = img_brand_{name}_map,",
            "    .reserved = NULL,",
            "};",
            "",
        ]
    with open(out_c, "w", encoding="utf-8") as f:
        f.write("\n".join(body))


def main() -> int:
    if not os.path.exists(SRC_LOGO):
        print(f"缺少原始素材: {SRC_LOGO}", file=sys.stderr)
        return 1

    alpha, text, arc = load_layers()
    sig = alpha > SIGNIFICANT_ALPHA

    runs = find_glyph_runs(text, sig)
    names = ["yue", "xian", "xing"]
    entries: dict[str, tuple] = {}

    for name, (x0, x1) in zip(names, runs):
        box = tight_bbox(text & sig, x0, x1)
        entries[name] = (
            box[2] - box[0], box[3] - box[1], box[0], box[1],
            crop(alpha, text, box),
            f"「{GLYPH_LABEL[name]}」字形",
        )

    arc_box = tight_bbox(arc & sig, 0, arc.shape[1])
    entries["arc"] = (
        arc_box[2] - arc_box[0], arc_box[3] - arc_box[1], arc_box[0], arc_box[1],
        crop(alpha, arc, arc_box),
        "品牌红弧",
    )

    glint = make_glint()
    entries["glint"] = (GLINT_W, GLINT_H, 0, 0, glint, "高光扫过条")

    # 覆盖率自检：所有可见原始像素都必须被某个资源覆盖，防止切分漏字
    covered = np.zeros_like(alpha, dtype=bool)
    for name, (w, h, x, y, data, _c) in entries.items():
        if name == "glint":
            continue
        covered[y:y + h, x:x + w] |= data > 0
    missing = sig & ~covered
    if missing.any():
        ys, xs = np.where(missing)
        print(
            f"错误：{int(missing.sum())} 个可见像素未被覆盖"
            f"（最大 alpha {int(alpha[missing].max())}，"
            f"x[{xs.min()}..{xs.max()}] y[{ys.min()}..{ys.max()}]）",
            file=sys.stderr,
        )
        return 2

    os.makedirs(OUT_DIR, exist_ok=True)
    emit(entries, os.path.join(OUT_DIR, "img_brand_logo.h"),
         os.path.join(OUT_DIR, "img_brand_logo.c"))

    total = 0
    for name, (w, h, x, y, data, _c) in entries.items():
        size = w * h
        total += size
        pos = "" if name == "glint" else f" @({x},{y})"
        print(f"  {name:6s} {w:3d}x{h:3d}  {size:6d} 字节{pos}")
    print(f"  合计 A8 数据 {total} 字节 ({total / 1024:.1f} KB)")
    print(f"  字形区间: {runs}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
