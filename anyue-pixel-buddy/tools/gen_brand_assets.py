#!/usr/bin/env python3
"""从 yuexianxing_anyue_pack_v2 生成 LVGL A8 品牌动画资源。

设计要点：
- 只从原始 lockup 位图提取红弧、「悦先行」主字形与「广州安粤」公司名字形，
  不重绘、不换字体、不改比例、不改弧线与版式。
- 输出 LV_COLOR_FORMAT_A8（1 字节/像素），运行时通过 image_recolor 上色，
  既保留原始字形与抗锯齿边缘，又能独立控制每个元素的透明度。
- 先按行投影切分上下两排（上排「悦先行」、下排「广州安粤」），
  再在各排内按列投影切分单字并记录原图绝对坐标，运行时按原坐标还原版式。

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
    SRC_REPO, "yuexianxing_anyue_pack_v2", "logo_layers", "lockup_dark_transparent_480.png"
)
OUT_DIR = os.path.abspath(os.path.join(_HERE, "..", "main", "ui", "assets"))

# ---- 品牌色（取自 yuexianxing_anyue_pack_v2 dark 主题规范与原始像素） ----
TEXT_RGB = (0xF0, 0xF5, 0xFA)     # 主字「悦先行」
COMPANY_RGB = (0xC4, 0xD0, 0xDB)  # 公司名「广州安粤」
ARC_RGB = (0xED, 0x00, 0x06)      # 原始红弧
BG_RGB = (0x0B, 0x16, 0x20)       # 深色舞台
GLINT_RGB = (0x7C, 0xFF, 0xD6)    # v2 薄荷绿高光

# 判定“可见像素”的 alpha 阈值。低于此值的像素仅作抗锯齿尾迹，
# 不参与边界计算，但只要落在元素外框内仍会完整保留。
SIGNIFICANT_ALPHA = 16

# ---- 高光条 ----
GLINT_W = 56
GLINT_PEAK = 150  # 峰值 alpha，保持“细腻”而非刺眼

GLYPH_LABEL = {
    "yue": "悦",
    "xian": "先",
    "xing": "行",
    "comp_guang": "广",
    "comp_zhou": "州",
    "comp_an": "安",
    "comp_yue": "粤",
}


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


def _contiguous_runs(counts: np.ndarray) -> list[tuple[int, int]]:
    """从一维投影数组提取非零连续区间（右端为开区间）。"""
    empty = counts == 0
    runs: list[tuple[int, int]] = []
    start = None
    for idx, is_empty in enumerate(empty):
        if not is_empty and start is None:
            start = idx
        elif is_empty and start is not None:
            runs.append((start, idx))
            start = None
    if start is not None:
        runs.append((start, len(empty)))
    return runs


def find_row_bands(mask: np.ndarray) -> list[tuple[int, int]]:
    """按可见像素的行投影找出上下两排文字区间（「悦先行」与「广州安粤」）。"""
    bands = _contiguous_runs(mask.sum(axis=1))
    if len(bands) != 2:
        raise RuntimeError(f"未找到两排文字区间，实际 {len(bands)} 段: {bands}")
    return bands


def find_glyph_runs(
    mask: np.ndarray, y0: int, y1: int, expected: int
) -> list[tuple[int, int]]:
    """在指定行区间 [y0, y1) 内按列投影找出 expected 个字形列区间（右端为开区间）。"""
    width = mask.shape[1]
    runs = _contiguous_runs(mask[y0:y1, :].sum(axis=0))

    # 只保留不触及画布边缘的区间，按宽度取前 expected 段再按水平位置排序
    inner = [r for r in runs if r[0] > 0 and r[1] < width]
    inner.sort(key=lambda t: -(t[1] - t[0]))
    if len(inner) < expected:
        raise RuntimeError(
            f"行区间 [{y0}, {y1}) 未找到 {expected} 段字形区间，实际 {len(inner)} 段: {inner}"
        )
    return sorted(inner[:expected])


def tight_bbox(
    mask: np.ndarray, x0: int, x1: int, y0: int = 0, y1: int | None = None
) -> tuple[int, int, int, int]:
    y_end = mask.shape[0] if y1 is None else y1
    sub = mask[y0:y_end, x0:x1]
    ys, xs = np.where(sub)
    return (
        x0 + int(xs.min()),
        y0 + int(ys.min()),
        x0 + int(xs.max()) + 1,
        y0 + int(ys.max()) + 1,
    )


def crop(alpha: np.ndarray, mask: np.ndarray, box) -> np.ndarray:
    x0, y0, x1, y1 = box
    out = alpha[y0:y1, x0:x1].copy()
    out[~mask[y0:y1, x0:x1]] = 0
    return out


def make_glint(glint_h: int) -> np.ndarray:
    """柔和高光条：水平高斯衰减，垂直两端轻微收敛。"""
    xs = np.arange(GLINT_W, dtype=np.float32)
    center = (GLINT_W - 1) / 2.0
    sigma = GLINT_W / 5.0
    hprof = np.exp(-((xs - center) ** 2) / (2.0 * sigma ** 2))

    ys = np.arange(glint_h, dtype=np.float32)
    cy = (glint_h - 1) / 2.0
    vprof = 1.0 - 0.55 * np.abs(ys - cy) / cy

    prof = np.outer(vprof, hprof)
    return np.clip(prof * GLINT_PEAK, 0, 255).astype(np.uint8)


def emit(
    entries: dict, lockup_box: tuple[int, int, int, int], out_h: str, out_c: str
) -> None:
    lx, ly, lw, lh = lockup_box
    lines = [
        "#pragma once",
        "",
        "/*",
        " * 本文件由 tools/gen_brand_assets.py 自动生成，请勿手工修改。",
        " * 红弧、「悦先行」主字形与「广州安粤」公司名全部取自",
        " * yuexianxing_anyue_pack_v2 原始 lockup 位图，",
        " * 未重绘、未替换字体、未改变比例与版式。",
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
        "/* 整体视觉包围盒（红弧 + 悦先行 + 广州安粤，供高光裁剪使用） */",
        f"#define BRAND_LOCKUP_X  {lx}",
        f"#define BRAND_LOCKUP_Y  {ly}",
        f"#define BRAND_LOCKUP_W  {lw}",
        f"#define BRAND_LOCKUP_H  {lh}",
        "",
        "/* 品牌色（sRGB，取自 yuexianxing_anyue_pack_v2 dark 主题） */",
        f"#define BRAND_COLOR_TEXT     0x{TEXT_RGB[0]:02X}{TEXT_RGB[1]:02X}{TEXT_RGB[2]:02X}",
        f"#define BRAND_COLOR_COMPANY  0x{COMPANY_RGB[0]:02X}{COMPANY_RGB[1]:02X}{COMPANY_RGB[2]:02X}",
        f"#define BRAND_COLOR_ARC      0x{ARC_RGB[0]:02X}{ARC_RGB[1]:02X}{ARC_RGB[2]:02X}",
        f"#define BRAND_COLOR_BG       0x{BG_RGB[0]:02X}{BG_RGB[1]:02X}{BG_RGB[2]:02X}",
        f"#define BRAND_COLOR_GLINT    0x{GLINT_RGB[0]:02X}{GLINT_RGB[1]:02X}{GLINT_RGB[2]:02X}",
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
    text_sig = text & sig

    bands = find_row_bands(text_sig)
    logo_y0, logo_y1 = bands[0]
    comp_y0, comp_y1 = bands[1]

    logo_runs = find_glyph_runs(text_sig, logo_y0, logo_y1, expected=3)
    comp_runs = find_glyph_runs(text_sig, comp_y0, comp_y1, expected=4)

    entries: dict[str, tuple] = {}

    for name, (x0, x1) in zip(["yue", "xian", "xing"], logo_runs):
        box = tight_bbox(text_sig, x0, x1, logo_y0, logo_y1)
        entries[name] = (
            box[2] - box[0], box[3] - box[1], box[0], box[1],
            crop(alpha, text, box),
            f"「{GLYPH_LABEL[name]}」字形",
        )

    comp_names = ["comp_guang", "comp_zhou", "comp_an", "comp_yue"]
    for name, (x0, x1) in zip(comp_names, comp_runs):
        box = tight_bbox(text_sig, x0, x1, comp_y0, comp_y1)
        entries[name] = (
            box[2] - box[0], box[3] - box[1], box[0], box[1],
            crop(alpha, text, box),
            f"公司名「{GLYPH_LABEL[name]}」字形",
        )

    arc_box = tight_bbox(arc & sig, 0, arc.shape[1])
    entries["arc"] = (
        arc_box[2] - arc_box[0], arc_box[3] - arc_box[1], arc_box[0], arc_box[1],
        crop(alpha, arc, arc_box),
        "品牌红弧",
    )

    lockup_x0 = min(x for (_w, _h, x, _y, _d, _c) in entries.values())
    lockup_y0 = min(y for (_w, _h, _x, y, _d, _c) in entries.values())
    lockup_x1 = max(x + w for (w, _h, x, _y, _d, _c) in entries.values())
    lockup_y1 = max(y + h for (_w, h, _x, y, _d, _c) in entries.values())
    lockup_box = (lockup_x0, lockup_y0, lockup_x1 - lockup_x0, lockup_y1 - lockup_y0)

    glint = make_glint(lockup_box[3])
    entries["glint"] = (GLINT_W, lockup_box[3], 0, 0, glint, "薄荷绿高光扫过条")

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
    emit(
        entries,
        lockup_box,
        os.path.join(OUT_DIR, "img_brand_logo.h"),
        os.path.join(OUT_DIR, "img_brand_logo.c"),
    )

    total = 0
    for name, (w, h, x, y, data, _c) in entries.items():
        size = w * h
        total += size
        pos = "" if name == "glint" else f" @({x},{y})"
        print(f"  {name:10s} {w:3d}x{h:3d}  {size:6d} 字节{pos}")
    print(f"  合计 A8 数据 {total} 字节 ({total / 1024:.1f} KB)")
    print(f"  行区间: {bands}")
    print(f"  主字形区间: {logo_runs}")
    print(f"  公司名区间: {comp_runs}")
    print(f"  整体包围盒: x={lockup_box[0]} y={lockup_box[1]} w={lockup_box[2]} h={lockup_box[3]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
