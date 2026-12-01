#!/usr/bin/env python3
"""笑虾虾（Xiao Xia Xia）吉祥物资产处理、去背对齐与预览合成管线。

功能：
1. 对纯白底生成图执行防渗透外轮廓抠图 + 边缘去白杂边（无白边适配深色 OLED）。
2. 将主体按统一基准框齐整摆放至 1024×1024 RGBA（支持各情绪帧垂直运动偏移）。
3. 通过本机 Headless Chrome 将可编辑 SVG 矢量贴纸/特效渲染为高精 RGBA 透明层并合成。
4. 拼装干净无边框水平 Sprite Sheet，生成 480×480 透明/深色 OLED 预览、动态 GIF 与 3×2 验收展板。
"""

from __future__ import annotations

from collections import deque
import os
import subprocess
import tempfile
from typing import Iterable

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

BASE_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
OLED_BG_RGB = (0x0B, 0x16, 0x2C)
LIGHT_BG_RGB = (0xF7, 0xF1, 0xE7)


def _dilate_bool(mask: np.ndarray, radius: int = 1) -> np.ndarray:
    if radius <= 0:
        return mask
    im = Image.fromarray((mask.astype(np.uint8) * 255), "L")
    k = radius * 2 + 1
    out = im.filter(ImageFilter.MaxFilter(k))
    return np.array(out) > 127


def _erode_bool(mask: np.ndarray, radius: int = 1) -> np.ndarray:
    if radius <= 0:
        return mask
    return ~_dilate_bool(~mask, radius)


def _flood_fill_exterior(walkable: np.ndarray) -> np.ndarray:
    """从图像四边向内广度优先遍历可通行背景像素，严格不穿透闭合轮廓内部。"""
    h, w = walkable.shape
    visited = np.zeros((h, w), dtype=bool)
    q: deque[tuple[int, int]] = deque()

    def push(y: int, x: int) -> None:
        if 0 <= y < h and 0 <= x < w and walkable[y, x] and not visited[y, x]:
            visited[y, x] = True
            q.append((y, x))

    for x in range(w):
        push(0, x)
        push(h - 1, x)
    for y in range(1, h - 1):
        push(y, 0)
        push(y, w - 1)

    while q:
        cy, cx = q.popleft()
        if cy > 0:
            push(cy - 1, cx)
        if cy + 1 < h:
            push(cy + 1, cx)
        if cx > 0:
            push(cy, cx - 1)
        if cx + 1 < w:
            push(cy, cx + 1)
    return visited


def matte_white_bg_to_rgba(
    im: Image.Image,
    white_thresh: int = 236,
    chroma_thresh: int = 20,
    barrier_close_radius: int = 2,
) -> Image.Image:
    """将纯白底水彩插画转为无白边 RGBA，完整保留白色上衣/高光/白袜内部区域。"""
    rgba = np.array(im.convert("RGBA"), dtype=np.uint8)
    rgb = rgba[:, :, :3].astype(np.int16)
    h, w, _ = rgb.shape

    min_c = rgb.min(axis=2)
    max_c = rgb.max(axis=2)
    chroma = max_c - min_c
    bright_neutral = (min_c >= white_thresh) & (chroma <= chroma_thresh)

    # 封闭外轮廓上的 1–2 px 微小断裂，避免外围洪水漏入白色衣领/脸部
    fg_barrier = ~bright_neutral
    if barrier_close_radius > 0:
        closed_fg = _erode_bool(_dilate_bool(fg_barrier, barrier_close_radius), barrier_close_radius)
    else:
        closed_fg = fg_barrier

    # 如果图像已有透明通道（alpha<128），直接作为可通行背景叠加
    if rgba[:, :, 3].min() < 250:
        pre_trans = rgba[:, :, 3] < 32
        walkable = (~closed_fg) | pre_trans
    else:
        walkable = ~closed_fg

    ext_bg = _flood_fill_exterior(walkable)

    # 将封闭补齐步误标但实际贴近外部的亮白毛刺也并入外部背景
    near_ext = _dilate_bool(ext_bg, 2) & bright_neutral
    ext_bg = ext_bg | near_ext

    alpha = np.full((h, w), 255, dtype=np.uint8)
    alpha[ext_bg] = 0

    # 对紧邻外部背景的 1–2 px 抗锯齿边界像素做平滑透亮化与去白边色移修正
    edge_zone = _dilate_bool(ext_bg, 2) & (~ext_bg)
    ys, xs = np.where(edge_zone)
    out_rgb = rgba[:, :, :3].astype(np.float32)

    for y, x in zip(ys, xs):
        r, g, b = out_rgb[y, x]
        lum = (r + g + b) / 3.0
        c_span = float(max(r, g, b) - min(r, g, b))
        if lum > 175.0 and c_span < 42.0:
            # 越接近纯白说明抗锯齿覆盖越薄：渐进降 alpha 并反推前景色
            a = float(np.clip((246.0 - lum) / 72.0, 0.08, 1.0))
            alpha[y, x] = int(round(a * 255.0))
            # 去白混合：C_orig = a * C_fg + (1 - a) * 255
            decontam = np.clip((out_rgb[y, x] - (1.0 - a) * 255.0) / max(a, 0.12), 0.0, 255.0)
            out_rgb[y, x] = decontam

    res = np.dstack([np.clip(out_rgb, 0, 255).astype(np.uint8), alpha])
    return Image.fromarray(res, "RGBA")


def normalize_character_canvas(
    char_rgba: Image.Image,
    canvas_size: int = 1024,
    target_height_ratio: float = 0.70,
    foot_anchor_ratio: float = 0.855,
    offset_x: int = 0,
    offset_y: int = 0,
) -> Image.Image:
    """将去背后的角色按统一身高比例与脚底基线摆放到 1024×1024 透明画布中。"""
    arr = np.array(char_rgba)
    ys, xs = np.where(arr[:, :, 3] > 24)
    if len(ys) == 0:
        raise RuntimeError("去背后角色为空图像")
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    cropped = char_rgba.crop((x0, y0, x1, y1))

    cw, ch = cropped.size
    target_h = int(round(canvas_size * target_height_ratio))
    scale = target_h / float(ch)
    target_w = int(round(cw * scale))
    max_w = int(round(canvas_size * 0.78))
    if target_w > max_w:
        scale = max_w / float(cw)
        target_w = max_w
        target_h = int(round(ch * scale))

    resized = cropped.resize((target_w, target_h), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (canvas_size, canvas_size), (0, 0, 0, 0))
    paste_x = (canvas_size - target_w) // 2 + offset_x
    paste_y = int(round(canvas_size * foot_anchor_ratio)) - target_h + offset_y
    canvas.alpha_composite(resized, (paste_x, paste_y))
    return canvas


def rasterize_svg_to_png(svg_path: str, out_png_path: str, size: int = 1024) -> None:
    """调用本地 Headless Chrome 将 SVG 高精度光栅化为指定尺寸的透明 RGBA PNG。"""
    with open(svg_path, "r", encoding="utf-8") as f:
        svg_text = f.read()

    html = f"""<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<style>
  html, body {{
    margin: 0; padding: 0; width: {size}px; height: {size}px;
    background: transparent !important; overflow: hidden;
  }}
  svg {{
    display: block; width: {size}px; height: {size}px;
  }}
</style>
</head>
<body>{svg_text}</body>
</html>"""
    with tempfile.NamedTemporaryFile("w", suffix=".html", encoding="utf-8", delete=False) as tf:
        tf.write(html)
        html_path = tf.name

    try:
        cmd = [
            CHROME_BIN,
            "--headless=new",
            "--disable-gpu",
            "--no-sandbox",
            "--force-device-scale-factor=1",
            "--default-background-color=00000000",
            "--hide-scrollbars",
            f"--window-size={size},{size}",
            f"--screenshot={out_png_path}",
            f"file://{html_path}",
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if proc.returncode != 0 or not os.path.exists(out_png_path):
            raise RuntimeError(f"Chrome SVG 光栅化失败: {proc.stderr}")
        im = Image.open(out_png_path).convert("RGBA")
        if im.size != (size, size):
            im = im.resize((size, size), Image.Resampling.LANCZOS)
        im.save(out_png_path)
    finally:
        if os.path.exists(html_path):
            os.remove(html_path)


def composite_layers(
    base_rgba: Image.Image,
    under_layers: Iterable[Image.Image] = (),
    over_layers: Iterable[Image.Image] = (),
) -> Image.Image:
    """按背景特效 → 角色主体 → 前景贴纸/特效顺序合成 1024×1024 RGBA 图像。"""
    out = Image.new("RGBA", base_rgba.size, (0, 0, 0, 0))
    for lyr in under_layers:
        out.alpha_composite(lyr)
    out.alpha_composite(base_rgba)
    for lyr in over_layers:
        out.alpha_composite(lyr)
    return out


def build_spritesheet(frame_paths: list[str], out_sheet_path: str) -> tuple[int, int]:
    """拼接水平无边框/无网格线/无文字的高清 RGBA Sprite Sheet。"""
    frames = [Image.open(p).convert("RGBA") for p in frame_paths]
    w, h = frames[0].size
    sheet = Image.new("RGBA", (w * len(frames), h), (0, 0, 0, 0))
    for i, fr in enumerate(frames):
        if fr.size != (w, h):
            raise RuntimeError(f"帧尺寸不一致: {frame_paths[i]} {fr.size} != {(w, h)}")
        sheet.paste(fr, (i * w, 0))
    sheet.save(out_sheet_path)
    return sheet.size


def make_device_previews(
    src_1024_path: str,
    out_trans_480: str,
    out_dark_480: str,
) -> None:
    im = Image.open(src_1024_path).convert("RGBA")
    im480 = im.resize((480, 480), Image.Resampling.LANCZOS)
    im480.save(out_trans_480)

    dark = Image.new("RGBA", (480, 480), OLED_BG_RGB + (255,))
    dark.alpha_composite(im480)
    dark.convert("RGB").save(out_dark_480)


def make_gif_preview(frame_paths: list[str], out_gif_path: str, duration_ms: int) -> None:
    pal_frames = []
    for p in frame_paths:
        fr = Image.open(p).convert("RGBA").resize((480, 480), Image.Resampling.LANCZOS)
        bg = Image.new("RGBA", (480, 480), OLED_BG_RGB + (255,))
        bg.alpha_composite(fr)
        pal_frames.append(bg.convert("RGB").convert("P", palette=Image.Palette.ADAPTIVE, colors=256))
    pal_frames[0].save(
        out_gif_path,
        save_all=True,
        append_images=pal_frames[1:],
        duration=duration_ms,
        loop=0,
        optimize=False,
    )


def audit_rgba_asset(path: str, expected_size: int = 1024) -> dict:
    im = Image.open(path).convert("RGBA")
    arr = np.array(im)
    h, w, _ = arr.shape
    a = arr[:, :, 3]
    corners = [int(a[0, 0]), int(a[0, w - 1]), int(a[h - 1, 0]), int(a[h - 1, w - 1])]
    ys, xs = np.where(a > 16)
    opaque_ratio = float((a > 16).sum()) / float(h * w)
    bbox = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1) if len(ys) else (0, 0, 0, 0)
    return {
        "path": path,
        "size_ok": (w, h) == (expected_size, expected_size),
        "corners_clear": max(corners) == 0,
        "opaque_ratio": round(opaque_ratio, 4),
        "bbox": bbox,
        "height_ratio": round((bbox[3] - bbox[1]) / float(h), 3) if len(ys) else 0.0,
    }
