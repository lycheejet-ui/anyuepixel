#!/usr/bin/env python3
"""生成笑虾虾（Xiao Xia Xia）六组情绪动画的帧级可编辑 SVG 特效、合成 20 帧高清 RGBA 动画、
拼装 6 张无边框 Sprite Sheet，并输出 Phase E 的 480×480 设备预览图、GIF 与 3×2 验收展板。
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mascot_pipeline as mp

ROOT = mp.BASE_DIR
WORK = os.path.join(ROOT, ".work")
FX_WORK = os.path.join(WORK, "anim_fx")
ANIM_DIR = os.path.join(ROOT, "animation")
SHEET_DIR = os.path.join(ROOT, "spritesheets")
PREV_DIR = os.path.join(ROOT, "previews")
EDIT_DIR = os.path.join(ROOT, "source", "editable")

ART_DIR = "/Users/JethroLai/.gemini/antigravity/brain/6abf4447-24f4-48bf-b4a9-cdad533e3da8"


def _write_and_rasterize(name: str, svg_body: str) -> Image.Image:
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">\n{svg_body}\n</svg>\n'
    svg_path = os.path.join(FX_WORK, f"{name}.svg")
    png_path = os.path.join(FX_WORK, f"{name}.png")
    with open(svg_path, "w", encoding="utf-8") as f:
        f.write(svg)
    mp.rasterize_svg_to_png(svg_path, png_path, 1024)
    return Image.open(png_path).convert("RGBA")


def _rasterize_batch(jobs: list[tuple[str, str]]) -> dict[str, Image.Image]:
    """并发调用 Chrome 光栅化并复用已生成且完整的 FX 缓存，将总耗时从 >120s 降至 ~15s。"""
    todo: list[tuple[str, str, str]] = []
    out: dict[str, Image.Image] = {}
    for name, svg_body in jobs:
        svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">\n{svg_body}\n</svg>\n'
        svg_path = os.path.join(FX_WORK, f"{name}.svg")
        png_path = os.path.join(FX_WORK, f"{name}.png")
        same_svg = False
        if os.path.exists(svg_path) and os.path.exists(png_path):
            with open(svg_path, "r", encoding="utf-8") as f:
                same_svg = (f.read() == svg)
        if not same_svg:
            with open(svg_path, "w", encoding="utf-8") as f:
                f.write(svg)
            todo.append((name, svg_path, png_path))
        else:
            out[name] = Image.open(png_path).convert("RGBA")

    if todo:
        print(f"Rasterizing {len(todo)} SVG FX layers (4 workers)...", flush=True)
        with ThreadPoolExecutor(max_workers=4) as pool:
            futs = [(n, p_out, pool.submit(mp.rasterize_svg_to_png, p_svg, p_out, 1024)) for (n, p_svg, p_out) in todo]
            for n, p_out, fut in futs:
                fut.result()
                out[n] = Image.open(p_out).convert("RGBA")
    return out


def build_per_frame_fx() -> dict[str, dict[str, Image.Image]]:
    os.makedirs(FX_WORK, exist_ok=True)
    jobs: list[tuple[str, str]] = []
    fx: dict[str, dict[str, Image.Image]] = {
        "happy": {}, "curious": {}, "surprised": {}, "sleepy": {}, "wake-up": {}, "low-battery": {},
    }

    # 1. HAPPY 4 帧贴纸（「哈哈~」）+ 扩散爱心星星
    sticker_defs = """
      <defs>
        <filter id="stickerShadow" x="-15%" y="-15%" width="130%" height="130%">
          <feDropShadow dx="0" dy="6" stdDeviation="6" flood-color="#570706" flood-opacity="0.28"/>
        </filter>
        <linearGradient id="badgeGrad" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stop-color="#FF6B6B"/>
          <stop offset="100%" stop-color="#E54042"/>
        </linearGradient>
        <g id="heart_pink">
          <path d="M0,12 C-18,-6 -34,8 -20,28 L0,46 L20,28 C34,8 18,-6 0,12 Z"
                fill="#FF7B89" stroke="#570706" stroke-width="5" stroke-linejoin="round"/>
          <ellipse cx="-9" cy="12" rx="4" ry="2.5" transform="rotate(-25 -9 12)" fill="#FFF8F0" opacity="0.85"/>
        </g>
        <g id="heart_coral">
          <path d="M0,10 C-15,-5 -28,6 -16,23 L0,38 L16,23 C28,6 15,-5 0,10 Z"
                fill="#FB9476" stroke="#570706" stroke-width="4.5" stroke-linejoin="round"/>
        </g>
        <g id="star_gold">
          <path d="M0,-26 L7,-8 L26,-8 L11,4 L16,23 L0,12 L-16,23 L-11,4 L-26,-8 L-7,-8 Z"
                fill="#FFD166" stroke="#570706" stroke-width="4.5" stroke-linejoin="round"/>
        </g>
        <g id="sparkle_gold">
          <path d="M0,-20 Q3,-3 20,0 Q3,3 0,20 Q-3,3 -20,0 Q-3,-3 0,-20 Z"
                fill="#FFF0A5" stroke="#570706" stroke-width="3.5" stroke-linejoin="round"/>
        </g>
      </defs>
    """
    happy_cfgs = [
        (815, 200, -10, 0.96, 0.0, 0.85),
        (815, 184, -13, 1.03, 12.0, 0.95),
        (820, 174, -7,  1.07, 26.0, 1.05),
        (815, 194, -11, 0.99, 10.0, 0.90),
    ]
    fx["happy"] = {}
    for idx, (sx, sy, rot, s_sc, spread, fx_sc) in enumerate(happy_cfgs, 1):
        body = f"""{sticker_defs}
        <g transform="translate({sx},{sy}) rotate({rot}) scale({s_sc})" filter="url(#stickerShadow)">
          <rect x="-156" y="-58" width="312" height="116" rx="54" ry="54" fill="#FFF8EC" stroke="#570706" stroke-width="10"/>
          <rect x="-140" y="-44" width="280" height="88" rx="42" ry="42" fill="url(#badgeGrad)" stroke="#F5CC79" stroke-width="5"/>
          <circle cx="-112" cy="-22" r="7" fill="#FFF8EC" opacity="0.85"/>
          <circle cx="114" cy="20" r="5" fill="#F5CC79" opacity="0.9"/>
          <text x="0" y="18" text-anchor="middle"
                font-family="'PingFang SC','Noto Sans SC','Heiti SC',sans-serif"
                font-size="58" font-weight="900" letter-spacing="3"
                fill="#FFFDF7" stroke="#570706" stroke-width="3" paint-order="stroke">哈哈~</text>
        </g>
        <use href="#heart_pink" transform="translate({162 - spread},{232 - spread*0.6}) rotate(-14) scale({fx_sc})"/>
        <use href="#star_gold" transform="translate({222 - spread*0.5},{138 - spread*0.7}) rotate(12) scale({fx_sc*0.92})"/>
        <use href="#sparkle_gold" transform="translate({120 - spread},{370}) scale({fx_sc*0.88})"/>
        <use href="#heart_coral" transform="translate({165 - spread},{612 + spread*0.5}) rotate(-18) scale({fx_sc*0.92})"/>
        <use href="#star_gold" transform="translate({860 + spread*0.6},{365}) rotate(-12) scale({fx_sc*0.95})"/>
        <use href="#heart_pink" transform="translate({870 + spread*0.7},{585 + spread*0.4}) rotate(16) scale({fx_sc*0.92})"/>
        """
        jobs.append((f"happy_over_{idx}", body))

    # 2. CURIOUS 3 帧大小问号节奏
    q_big = """
      <path d="M-26,-42 C-26,-78 36,-82 38,-40 C40,-10 4,-6 4,20" fill="none" stroke="#570706" stroke-width="26" stroke-linecap="round"/>
      <path d="M-26,-42 C-26,-78 36,-82 38,-40 C40,-10 4,-6 4,20" fill="none" stroke="#FFB74D" stroke-width="14" stroke-linecap="round"/>
      <circle cx="4" cy="48" r="13" fill="#FFB74D" stroke="#570706" stroke-width="6"/>
    """
    q_small = """
      <path d="M-26,-42 C-26,-78 36,-82 38,-40 C40,-10 4,-6 4,20" fill="none" stroke="#570706" stroke-width="28" stroke-linecap="round"/>
      <path d="M-26,-42 C-26,-78 36,-82 38,-40 C40,-10 4,-6 4,20" fill="none" stroke="#FF8A65" stroke-width="15" stroke-linecap="round"/>
      <circle cx="4" cy="48" r="14" fill="#FF8A65" stroke="#570706" stroke-width="6.5"/>
    """
    jobs += [
        ("curious_over_1", f'<g transform="translate(815,212) rotate(10) scale(0.86)">{q_big}</g>'),
        ("curious_over_2", f'<g transform="translate(815,196) rotate(13) scale(1.02)">{q_big}</g><g transform="translate(898,292) rotate(22) scale(0.60)">{q_small}</g>'),
        ("curious_over_3", f'<g transform="translate(822,184) rotate(17) scale(1.06)">{q_big}</g><g transform="translate(904,274) rotate(26) scale(0.66)">{q_small}</g>'),
    ]

    # 3. SURPRISED 3 帧惊跳特效
    jobs += [
        ("surprised_over_1", """
          <g stroke="#FFD166" stroke-width="7" stroke-linecap="round" opacity="0.75">
            <line x1="210" y1="225" x2="178" y2="205"/><line x1="814" y1="225" x2="846" y2="205"/>
          </g>
        """),
        ("surprised_over_3", """
          <g stroke="#FFD166" stroke-width="7" stroke-linecap="round" opacity="0.45">
            <line x1="150" y1="185" x2="105" y2="155"/><line x1="874" y1="185" x2="919" y2="155"/>
          </g>
          <path d="M148,470 C148,470 116,510 126,530 C134,547 162,547 170,530 C180,510 148,470 148,470 Z" fill="#8BE9FD" stroke="#570706" stroke-width="5.5"/>
          <path d="M882,475 C882,475 854,512 863,530 C870,545 894,545 901,530 C910,512 882,475 882,475 Z" fill="#8BE9FD" stroke="#570706" stroke-width="5.5"/>
        """),
    ]

    # 4. SLEEPY 3 帧：泡泡从小变大再破裂 + Zzz 上浮
    moon_and_defs = """
      <defs>
        <radialGradient id="bGrad" cx="35%" cy="30%" r="65%">
          <stop offset="0%" stop-color="#FFFFFF" stop-opacity="0.94"/>
          <stop offset="55%" stop-color="#B8E4FF" stop-opacity="0.58"/>
          <stop offset="100%" stop-color="#88C8F2" stop-opacity="0.75"/>
        </radialGradient>
      </defs>
      <g transform="translate(175, 195) rotate(-18)">
        <path d="M22,-48 C-16,-48 -42,-16 -42,18 C-42,54 -14,76 26,74 C-2,64 -14,38 -10,8 C-6,-20 8,-38 22,-48 Z"
              fill="#FFE082" stroke="#570706" stroke-width="5.5" stroke-linejoin="round"/>
      </g>
    """
    jobs += [
        ("sleepy_over_1", f"""{moon_and_defs}
          <g transform="translate(550, 494)">
            <circle cx="0" cy="0" r="18" fill="url(#bGrad)" stroke="#570706" stroke-width="4"/>
            <ellipse cx="-6" cy="-6" rx="5" ry="3" transform="rotate(-30 -6 -6)" fill="#FFFFFF" opacity="0.9"/>
          </g>
          <g stroke-linejoin="round" stroke-linecap="round" fill="none">
            <path d="M750,275 L790,275 L750,318 L790,318" stroke="#570706" stroke-width="14"/>
            <path d="M750,275 L790,275 L750,318 L790,318" stroke="#B7E1FF" stroke-width="7"/>
            <path d="M815,205 L865,205 L815,260 L865,260" stroke="#570706" stroke-width="16"/>
            <path d="M815,205 L865,205 L815,260 L865,260" stroke="#9FD6FF" stroke-width="8.5"/>
          </g>
        """),
        ("sleepy_over_2", f"""{moon_and_defs}
          <g transform="translate(566, 504)">
            <circle cx="0" cy="0" r="38" fill="url(#bGrad)" stroke="#570706" stroke-width="4.5"/>
            <ellipse cx="-12" cy="-13" rx="11" ry="6.5" transform="rotate(-30 -12 -13)" fill="#FFFFFF" opacity="0.9"/>
          </g>
          <g stroke-linejoin="round" stroke-linecap="round" fill="none">
            <path d="M755,250 L795,250 L755,293 L795,293" stroke="#570706" stroke-width="14"/>
            <path d="M755,250 L795,250 L755,293 L795,293" stroke="#B7E1FF" stroke-width="7"/>
            <path d="M820,175 L874,175 L820,234 L874,234" stroke="#570706" stroke-width="17"/>
            <path d="M820,175 L874,175 L820,234 L874,234" stroke="#9FD6FF" stroke-width="9"/>
            <path d="M888,92 L950,92 L888,160 L950,160" stroke="#570706" stroke-width="19"/>
            <path d="M888,92 L950,92 L888,160 L950,160" stroke="#85C7FF" stroke-width="10"/>
          </g>
        """),
        ("sleepy_over_3", f"""{moon_and_defs}
          <g transform="translate(566, 496)" stroke="#B8E4FF" stroke-width="5" stroke-linecap="round">
            <circle cx="0" cy="0" r="24" fill="none" stroke-dasharray="10 12" opacity="0.85"/>
            <circle cx="-26" cy="-18" r="5" fill="#FFFFFF" stroke="#570706" stroke-width="2.5"/>
            <circle cx="28" cy="-14" r="4" fill="#FFFFFF" stroke="#570706" stroke-width="2.5"/>
            <circle cx="18" cy="24" r="5" fill="#FFFFFF" stroke="#570706" stroke-width="2.5"/>
          </g>
          <g stroke-linejoin="round" stroke-linecap="round" fill="none" opacity="0.82">
            <path d="M770,222 L810,222 L770,264 L810,264" stroke="#570706" stroke-width="14"/>
            <path d="M770,222 L810,222 L770,264 L810,264" stroke="#B7E1FF" stroke-width="7"/>
            <path d="M840,138 L898,138 L840,198 L898,198" stroke="#570706" stroke-width="18"/>
            <path d="M840,138 L898,138 L840,198 L898,198" stroke="#85C7FF" stroke-width="9.5"/>
          </g>
        """),
    ]

    # 5. WAKE-UP 4 帧：晨曦光渐强 + 早茶蒸汽上升、扩散、消散
    def sunrise_svg(core_op: float, ray_op: float) -> str:
        return f"""
        <defs>
          <radialGradient id="sc" cx="50%" cy="54%" r="46%">
            <stop offset="0%" stop-color="#FFE699" stop-opacity="{core_op}"/>
            <stop offset="50%" stop-color="#FFC166" stop-opacity="{core_op*0.45:.2f}"/>
            <stop offset="100%" stop-color="#FF9E4A" stop-opacity="0"/>
          </radialGradient>
          <radialGradient id="rf" cx="512" cy="520" r="440" gradientUnits="userSpaceOnUse">
            <stop offset="0%" stop-color="#FFF0B3" stop-opacity="{ray_op}"/>
            <stop offset="45%" stop-color="#FFD27D" stop-opacity="{ray_op*0.72:.2f}"/>
            <stop offset="82%" stop-color="#FFB347" stop-opacity="{ray_op*0.24:.2f}"/>
            <stop offset="100%" stop-color="#FFB347" stop-opacity="0"/>
          </radialGradient>
        </defs>
        <circle cx="512" cy="520" r="465" fill="url(#sc)"/>
        <g fill="url(#rf)">
          <polygon points="512,520 456,55 568,55"/>
          <polygon points="512,520 205,115 305,72"/>
          <polygon points="512,520 719,72 819,115"/>
          <polygon points="512,520 68,365 110,255"/>
          <polygon points="512,520 914,255 956,365"/>
        </g>"""

    jobs += [
        ("wakeup_under_1", sunrise_svg(0.36, 0.16)),
        ("wakeup_under_2", sunrise_svg(0.55, 0.30)),
        ("wakeup_under_4", sunrise_svg(0.86, 0.56)),
        ("wakeup_over_2", """
          <g stroke="#C7947A" stroke-width="3.5" fill="#FFF8EE" opacity="0.85">
            <path d="M448,162 C432,148 438,124 460,122 C466,104 494,104 500,122 C518,124 522,148 504,162 Z"/>
            <circle cx="545" cy="138" r="10"/>
          </g>"""),
        ("wakeup_over_4", """
          <g stroke="#D4A68E" stroke-width="3" fill="#FFFDF8" opacity="0.58">
            <path d="M418,92 C398,78 404,56 426,54 C432,38 458,38 464,54 C482,56 486,78 466,92 Z"/>
            <path d="M565,86 C548,74 554,54 574,52 C580,38 604,38 608,52 C624,54 628,74 610,86 Z"/>
            <circle cx="512" cy="42" r="7"/>
          </g>"""),
    ]

    # 6. LOW-BATTERY 3 帧：红色电池最后一格闪烁 + 泪光闪烁
    def bat_svg(bar_fill: str, bar_op: float, tear_y: int, glow: bool = False) -> str:
        glow_attr = ' stroke="#FF7582" stroke-width="4"' if glow else ' stroke="#FF8A93" stroke-width="2"'
        return f"""
        <g transform="translate(835, 220) rotate(6)">
          <rect x="-76" y="-44" width="138" height="88" rx="18" ry="18" fill="#FFF8EC" stroke="#570706" stroke-width="7"/>
          <rect x="60" y="-20" width="16" height="40" rx="6" ry="6" fill="#FFF8EC" stroke="#570706" stroke-width="6"/>
          <rect x="-64" y="-32" width="114" height="64" rx="10" ry="10" fill="#261B24" stroke="#570706" stroke-width="4"/>
          <rect x="-54" y="-22" width="24" height="44" rx="5" ry="5" fill="{bar_fill}" opacity="{bar_op}"{glow_attr}/>
          <rect x="-22" y="-22" width="24" height="44" rx="5" ry="5" fill="#3D2B36" opacity="0.7"/>
          <rect x="10" y="-22" width="24" height="44" rx="5" ry="5" fill="#3D2B36" opacity="0.7"/>
        </g>
        <path d="M168,{tear_y} C168,{tear_y} 148,{tear_y+32} 156,{tear_y+46} C162,{tear_y+56} 176,{tear_y+56} 182,{tear_y+46} C190,{tear_y+32} 168,{tear_y} 168,{tear_y} Z"
              fill="#B5E3FF" stroke="#570706" stroke-width="4"/>
        """

    jobs += [
        ("lowbat_over_1", bat_svg("#FF3B47", 1.0, 386, False)),
        ("lowbat_over_2", bat_svg("#6E242C", 0.45, 404, False)),
        ("lowbat_over_3", bat_svg("#FF2434", 1.0, 392, True)),
    ]

    imgs = _rasterize_batch(jobs)
    for i in range(1, 5):
        fx["happy"][f"over_{i}"] = imgs[f"happy_over_{i}"]
    for i in range(1, 4):
        fx["curious"][f"over_{i}"] = imgs[f"curious_over_{i}"]
        fx["sleepy"][f"over_{i}"] = imgs[f"sleepy_over_{i}"]
        fx["low-battery"][f"over_{i}"] = imgs[f"lowbat_over_{i}"]

    fx["surprised"]["over_1"] = imgs["surprised_over_1"]
    fx["surprised"]["over_2"] = Image.open(os.path.join(WORK, "fx_surprised.png")).convert("RGBA")
    fx["surprised"]["over_3"] = imgs["surprised_over_3"]

    fx["wake-up"]["under_1"] = imgs["wakeup_under_1"]
    fx["wake-up"]["under_2"] = imgs["wakeup_under_2"]
    fx["wake-up"]["under_3"] = Image.open(os.path.join(WORK, "fx_wake-up_sunrise.png")).convert("RGBA")
    fx["wake-up"]["under_4"] = imgs["wakeup_under_4"]
    fx["wake-up"]["over_1"] = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    fx["wake-up"]["over_2"] = imgs["wakeup_over_2"]
    fx["wake-up"]["over_3"] = Image.open(os.path.join(WORK, "fx_wake-up_steam.png")).convert("RGBA")
    fx["wake-up"]["over_4"] = imgs["wakeup_over_4"]
    return fx


FRAME_SPECS = {
    "happy": {
        "duration_ms": 200,
        "frames": [
            dict(src=f"{ART_DIR}/happy_frame_01_v2_1796080322743.jpg", h=0.70, fy=0.86, dy=0, rot=0.0, under=[], over=["over_1"]),
            dict(src=f"{ART_DIR}/xiaoxiaxia_happy_1796080099492.jpg", h=0.70, fy=0.86, dy=-22, rot=0.0, under=[], over=["over_2"]),
            dict(src=f"{ART_DIR}/happy_frame_03_v3_1796080339587.jpg", h=0.70, fy=0.86, dy=-30, rot=0.0, under=[], over=["over_3"]),
            dict(src=f"{ART_DIR}/happy_frame_04_v2_1796080327545.jpg", h=0.69, fy=0.865, dy=4, rot=0.0, under=[], over=["over_4"]),
        ],
    },
    "curious": {
        "duration_ms": 340,
        "frames": [
            dict(src=f"{ART_DIR}/xiaoxiaxia_curious_1796080102654.jpg", h=0.70, fy=0.86, dy=0, rot=-2.5, under=[], over=["over_1"]),
            dict(src=f"{ART_DIR}/curious_frame02_white_v2_1796080340130.jpg", h=0.70, fy=0.86, dy=0, rot=-7.5, under=[], over=["over_2"]),
            dict(src=f"{ART_DIR}/curious_frame_03_v3_1796080359757.jpg", h=0.70, fy=0.86, dy=0, rot=-5.0, under=[], over=["over_3"]),
        ],
    },
    "surprised": {
        "duration_ms": 170,
        "frames": [
            dict(src=f"{ART_DIR}/surprised_frame01_anticipation_1796080351888.jpg", h=0.66, fy=0.875, dy=0, rot=0.0, under=[], over=["over_1"]),
            dict(src=f"{ART_DIR}/xiaoxiaxia_surprised_v2_1796080121404.jpg", h=0.69, fy=0.80, dy=-12, rot=0.0, under=[], over=["over_2"]),
            dict(src=f"{ART_DIR}/surprised_frame_03_1796080352175.jpg", h=0.67, fy=0.875, dy=0, rot=0.0, under=[], over=["over_3"]),
        ],
    },
    "sleepy": {
        "duration_ms": 480,
        "frames": [
            dict(src=f"{ART_DIR}/xiaoxiaxia_sleepy_v3_1796080143753.jpg", h=0.68, fy=0.87, dy=0, rot=0.0, under=[], over=["over_1"]),
            dict(src=f"{ART_DIR}/sleepy_frame02_v3_1796080378855.jpg", h=0.67, fy=0.878, dy=0, rot=-2.5, under=[], over=["over_2"]),
            dict(src=f"{ART_DIR}/sleepy_frame_03_v3_1796080382643.jpg", h=0.68, fy=0.868, dy=0, rot=1.5, under=[], over=["over_3"]),
        ],
    },
    "wake-up": {
        "duration_ms": 320,
        "frames": [
            dict(src=f"{ART_DIR}/wake_up_frame01_1796080423066.jpg", h=0.65, fy=0.875, dy=0, rot=0.0, under=["under_1"], over=["over_1"]),
            dict(src=f"{ART_DIR}/wake_up_frame02_mid_yawn_1796080366756.jpg", h=0.69, fy=0.87, dy=0, rot=0.0, under=["under_2"], over=["over_2"]),
            dict(src=f"{ART_DIR}/xiaoxiaxia_wakeup_v3_1796080150362.jpg", h=0.73, fy=0.87, dy=0, rot=0.0, under=["under_3"], over=["over_3"]),
            dict(src=f"{ART_DIR}/xiaoxiaxia_wakeup_frame04_1796080365232.jpg", h=0.70, fy=0.865, dy=0, rot=0.0, under=["under_4"], over=["over_4"]),
        ],
    },
    "low-battery": {
        "duration_ms": 480,
        "frames": [
            dict(src=f"{ART_DIR}/xiaoxiaxia_low_battery_1796080115206.jpg", h=0.67, fy=0.87, dy=0, rot=0.0, under=[], over=["over_1"]),
            dict(src=f"{ART_DIR}/low_battery_frame02_white_v3_1796080407489.jpg", h=0.655, fy=0.878, dy=0, rot=0.0, under=[], over=["over_2"]),
            dict(src=f"{ART_DIR}/low_battery_frame03_blink_1796080373300.jpg", h=0.665, fy=0.872, dy=0, rot=0.0, under=[], over=["over_3"]),
        ],
    },
}


def write_state_editable_svg(state: str, fx_refs: list[str]) -> None:
    """为每种情绪生成引用静态主体与矢量特效层的可编辑分层 SVG 源文件。"""
    layers = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">',
        f'  <!-- 笑虾虾（{state}）可编辑分层工程文件：背景特效 → 静态主视觉引用 → 矢量特效/贴纸引用 -->',
        f'  <g id="layer_character">',
        f'    <image href="../../static/{state}.png" x="0" y="0" width="1024" height="1024"/>',
        f'  </g>',
    ]
    for idx, ref in enumerate(fx_refs, 1):
        layers.append(f'  <g id="layer_fx_{idx}" data-source="{ref}"/>')
    layers.append("</svg>\n")
    out_svg = os.path.join(EDIT_DIR, f"state_{state}.svg")
    with open(out_svg, "w", encoding="utf-8") as f:
        f.write("\n".join(layers))


def build_showcase_boards(states: list[str]) -> None:
    try:
        font = ImageFont.truetype("/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf", 22)
    except Exception:
        font = ImageFont.load_default()

    # 1. showcase_3x2_dark_oled.png (1440 x 960, exact 480x480 cells)
    dark_board = Image.new("RGB", (1440, 960), mp.OLED_BG_RGB)
    d_draw = ImageDraw.Draw(dark_board)
    for idx, st in enumerate(states):
        r, c = divmod(idx, 3)
        tile = Image.open(os.path.join(PREV_DIR, "device_480_dark_oled", f"{st}.png")).convert("RGB")
        dark_board.paste(tile, (c * 480, r * 480))
        d_draw.rectangle([c * 480, r * 480, (c + 1) * 480 - 1, (r + 1) * 480 - 1], outline=(38, 66, 110), width=1)
        d_draw.text((c * 480 + 16, r * 480 + 12), st.upper(), fill=(124, 255, 214), font=font)
    dark_board.save(os.path.join(PREV_DIR, "showcase_3x2_dark_oled.png"))

    # 2. showcase_3x2_light.png (1440 x 960, exact 480x480 cells on warm cream card)
    light_board = Image.new("RGB", (1440, 960), mp.LIGHT_BG_RGB)
    l_draw = ImageDraw.Draw(light_board)
    for idx, st in enumerate(states):
        r, c = divmod(idx, 3)
        tile = Image.open(os.path.join(PREV_DIR, "device_480_transparent", f"{st}.png")).convert("RGBA")
        light_board.paste(tile, (c * 480, r * 480), tile)
        l_draw.rectangle([c * 480, r * 480, (c + 1) * 480 - 1, (r + 1) * 480 - 1], outline=(215, 198, 178), width=1)
        l_draw.text((c * 480 + 16, r * 480 + 12), st.upper(), fill=(87, 7, 6), font=font)
    light_board.save(os.path.join(PREV_DIR, "showcase_3x2_light.png"))


def main() -> int:
    fx = build_per_frame_fx()
    states = ["happy", "curious", "surprised", "sleepy", "wake-up", "low-battery"]

    try:
        font_qa = ImageFont.truetype("/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf", 22)
    except Exception:
        font_qa = ImageFont.load_default()

    # Stack all 6 sprite sheets onto #0B162C for QA inspection (cell width 320px/frame)
    qa_rows = []

    for st in states:
        spec = FRAME_SPECS[st]
        st_dir = os.path.join(ANIM_DIR, st)
        os.makedirs(st_dir, exist_ok=True)
        frame_paths: list[str] = []
        frame_arrays: list[np.ndarray] = []

        for idx, fc in enumerate(spec["frames"], 1):
            raw = Image.open(fc["src"]).convert("RGB")
            matted = mp.matte_white_bg_to_rgba(raw)
            norm = mp.normalize_character_canvas(
                matted, target_height_ratio=fc["h"], foot_anchor_ratio=fc["fy"], offset_y=fc["dy"]
            )
            if fc["rot"] != 0.0:
                norm = norm.rotate(fc["rot"], resample=Image.Resampling.BICUBIC, center=(512, 860))

            unders = [fx[st][k] for k in fc["under"]]
            overs = [fx[st][k] for k in fc["over"]]
            comp = mp.composite_layers(norm, under_layers=unders, over_layers=overs)

            out_f = os.path.join(st_dir, f"{st}_{idx:02d}.png")
            comp.save(out_f)
            frame_paths.append(out_f)
            audit = mp.audit_rgba_asset(out_f)
            if not audit["size_ok"] or not audit["corners_clear"]:
                raise RuntimeError(f"帧自检失败: {audit}")
            frame_arrays.append(np.array(comp))
            print(f"  [FRAME] {st}_{idx:02d}.png  height_ratio={audit['height_ratio']} corners_clear={audit['corners_clear']}")

        # 确认同组动画相邻帧之间确实有实质动作差异（非复制静态图凑数）
        for i in range(len(frame_arrays) - 1):
            diff = float(np.abs(frame_arrays[i].astype(np.int16) - frame_arrays[i + 1].astype(np.int16)).mean())
            if diff < 0.5:
                raise RuntimeError(f"{st} 相邻帧 {i+1}->{i+2} 差异过小 ({diff:.3f})，疑似重复帧")

        # 拼装无边框水平 Sprite Sheet
        sheet_p = os.path.join(SHEET_DIR, f"{st}_sheet.png")
        sw, sh = mp.build_spritesheet(frame_paths, sheet_p)
        print(f"  [SHEET] {st}_sheet.png  {sw}x{sh} ({len(frame_paths)} frames)")

        # 为 QA 展板缩放一行（每帧 320×320 贴于 #0B162C）
        row_im = Image.new("RGB", (320 * 4, 340), mp.OLED_BG_RGB)
        r_draw = ImageDraw.Draw(row_im)
        for j, fp in enumerate(frame_paths):
            fr = Image.open(fp).convert("RGBA").resize((320, 320), Image.Resampling.LANCZOS)
            row_im.paste(fr, (j * 320, 20), fr)
            r_draw.rectangle([j * 320, 20, (j + 1) * 320 - 1, 339], outline=(40, 70, 115), width=1)
        r_draw.text((10, 0), f"{st.upper()} ({len(frame_paths)} frames @ {spec['duration_ms']}ms)", fill=(124, 255, 214), font=font_qa)
        qa_rows.append(row_im)

        # Phase E: 480x480 透明 / 深色 OLED 预览图与循环 GIF
        static_p = os.path.join(ROOT, "static", f"{st}.png")
        t480 = os.path.join(PREV_DIR, "device_480_transparent", f"{st}.png")
        d480 = os.path.join(PREV_DIR, "device_480_dark_oled", f"{st}.png")
        mp.make_device_previews(static_p, t480, d480)
        gif_p = os.path.join(PREV_DIR, "gif", f"{st}.gif")
        mp.make_gif_preview(frame_paths, gif_p, spec["duration_ms"])

        # 可编辑分层 SVG 工程文件
        fx_list = [f"fx_{st}.svg"] if st != "wake-up" else ["fx_wake-up_sunrise.svg", "fx_wake-up_steam.svg"]
        if st == "happy":
            fx_list = ["sticker_haha.svg", "fx_happy.svg"]
        write_state_editable_svg(st, fx_list)

    build_showcase_boards(states)

    # 拼装全 6 组 Sprite Sheet 总览 QA 图（仅用于审阅）
    qa_sheet = Image.new("RGB", (1280, 340 * len(qa_rows)), mp.OLED_BG_RGB)
    for i, r_im in enumerate(qa_rows):
        qa_sheet.paste(r_im, (0, i * 340))
    qa_sheet.save(os.path.join(WORK, "qa_sheets_overview.png"))
    print("ALL 20 FRAMES, 6 SHEETS, 6 PREVIEWS, 6 GIFS & 2 SHOWCASE BOARDS COMPLETE.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
