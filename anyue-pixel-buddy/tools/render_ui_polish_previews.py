#!/usr/bin/env python3
"""Render native 480x480 screenshots for UI Polish (Mascot +15%, Weather & Market composition)."""

from __future__ import annotations

import struct
import zlib
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

PROJ_ROOT = Path(__file__).resolve().parents[1]
PACK_PATH = PROJ_ROOT / "main" / "ui" / "assets" / "xiaoxiaxia_pack.bin"
OUT_DIR = Path("/Users/JethroLai/.gemini/antigravity/brain/6abf4447-24f4-48bf-b4a9-cdad533e3da8/ui_polish_previews")

FONT_MED = "/Users/JethroLai/Library/Fonts/NotoSansSC-Medium.ttf"
FONT_SEMI = "/Users/JethroLai/Library/Fonts/NotoSansSC-SemiBold.ttf"

F24 = ImageFont.truetype(FONT_MED, 24)
F30 = ImageFont.truetype(FONT_MED, 30)
F36 = ImageFont.truetype(FONT_SEMI, 36)
F56 = ImageFont.truetype(FONT_SEMI, 56)
F96 = ImageFont.truetype(FONT_SEMI, 96)

C_BG = (11, 22, 32)
C_MASCOT_BG = (8, 20, 32)  # RGB565-quantized 0x0B1620
C_SURF = (19, 30, 41)
C_CARD = (22, 36, 51)
C_BDR = (36, 52, 71)
C_TXT = (250, 247, 240)
C_SUB = (212, 223, 229)
C_AMBER = (230, 169, 74)
C_GREEN = (77, 196, 150)
C_MKT_RED = (232, 107, 111)
C_MKT_GREEN = (77, 196, 150)


def load_xiaoxiaxia_frame(frame_idx: int) -> Image.Image:
    raw = PACK_PATH.read_bytes()
    magic, version, count, w, h, _ = struct.unpack_from("<4sHHHHI", raw, 0)
    assert magic == b"XXXP" and version == 1 and frame_idx < count
    off, comp_sz, raw_sz = struct.unpack_from("<III", raw, 16 + frame_idx * 12)
    dec = zlib.decompress(raw[off:off + comp_sz])
    assert len(dec) == raw_sz
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            v = struct.unpack_from("<H", dec, (y * w + x) * 2)[0]
            px[x, y] = (
                ((v >> 11) & 0x1F) * 255 // 31,
                ((v >> 5) & 0x3F) * 255 // 63,
                (v & 0x1F) * 255 // 31,
            )
    return im


def save_with_bezel(im: Image.Image, name: str):
    mask = Image.new("L", (480, 480), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, 479, 479], radius=52, fill=255)
    out = Image.new("RGB", (480, 480), (0, 0, 0))
    out.paste(im, (0, 0), mask)
    ImageDraw.Draw(out).rounded_rectangle([0, 0, 479, 479], radius=52, outline=(34, 46, 58), width=1)
    out.save(OUT_DIR / name)


def vgrad_card(im: Image.Image, box: tuple[int, int, int, int], top_c, bot_c, radius: int, border=None):
    x1, y1, x2, y2 = box
    w, h = x2 - x1, y2 - y1
    grad = Image.new("RGB", (w, h))
    gp = grad.load()
    for y in range(h):
        t = y / max(1, h - 1)
        c = tuple(int(top_c[i] * (1 - t) + bot_c[i] * t) for i in range(3))
        for x in range(w):
            gp[x, y] = c
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius=radius, fill=255)
    im.paste(grad, (x1, y1), mask)
    if border is not None:
        ImageDraw.Draw(im).rounded_rectangle([x1, y1, x2 - 1, y2 - 1], radius=radius, outline=border, width=1)


def render_mascot(frame_idx: int, bubble: str, filename: str):
    im = Image.new("RGB", (480, 480), C_MASCOT_BG)
    d = ImageDraw.Draw(im)
    mascot = load_xiaoxiaxia_frame(frame_idx)
    mw, mh = mascot.size
    # LV_ALIGN_CENTER, 0, 16
    x0 = (480 - mw) // 2
    y0 = (480 - mh) // 2 + 16
    im.paste(mascot, (x0, y0))
    # Top-left Lv pill (32, 26)
    d.rounded_rectangle([32, 26, 158, 74], radius=18, fill=C_SURF, outline=C_BDR, width=1)
    d.ellipse([48, 45, 58, 55], fill=C_AMBER)
    d.text((66, 50), "Lv.3", font=F30, fill=C_SUB, anchor="lm")
    # Top-right speech bubble (-32, 24)
    if bubble:
        bw = max(132, int(d.textlength(bubble, font=F30)) + 44)
        bx1 = 448 - bw
        d.rounded_rectangle([bx1, 24, 448, 74], radius=20, fill=C_CARD, outline=(45, 69, 94), width=1)
        d.text(((bx1 + 448) // 2, 49), bubble, font=F30, fill=C_TXT, anchor="mm")
    save_with_bezel(im, filename)


def render_weather(top_c, bot_c, temp: str, cond: str, rng: str, icon_kind: str, pill: str | None, filename: str):
    im = Image.new("RGB", (480, 480), C_BG)
    vgrad_card(im, (8, 8, 472, 472), top_c, bot_c, 44)
    d = ImageDraw.Draw(im)
    # Top-left city (card pad 30,26 -> inner left x=38, y=36)
    d.text((38, 36), "广州", font=F36, fill=C_TXT, anchor="lt")
    if pill:
        d.rounded_rectangle([358, 36, 442, 74], radius=14, fill=(29, 40, 56), outline=C_AMBER, width=1)
        d.text((400, 55), pill, font=F24, fill=C_AMBER, anchor="mm")

    # Center hero temp_row: LV_ALIGN_CENTER, +8, -42 -> center around (248, 198)
    tw = d.textlength(temp, font=F96)
    dw = d.textlength("°", font=F36)
    total_w = tw + 4 + dw
    tx = 248 - total_w / 2
    d.text((tx, 198), temp, font=F96, fill=(255, 255, 255), anchor="lm")
    d.text((tx + tw + 4, 166), "°", font=F36, fill=(255, 255, 255), anchor="lm")

    # Center cond_row: LV_ALIGN_CENTER, 0, +48 -> center around (240, 288)
    cw = d.textlength(cond, font=F36)
    row_w = 58 + 14 + cw
    ix = int(240 - row_w / 2)
    iy = 288 - 29
    if icon_kind == "sunny":
        d.ellipse([ix + 10, iy + 10, ix + 44, iy + 44], fill=(255, 213, 90))
    else:
        # Cloud + rain drops
        d.ellipse([ix + 14, iy + 12, ix + 40, iy + 36], fill=(255, 255, 255))
        d.rounded_rectangle([ix + 6, iy + 20, ix + 50, iy + 38], radius=9, fill=(255, 255, 255))
        for k in range(3):
            fx = ix + 13 + k * 11
            d.rounded_rectangle([fx, iy + 41, fx + 4, iy + 52], radius=2, fill=(136, 226, 255))
    d.text((ix + 58 + 14, 288), cond, font=F36, fill=C_TXT, anchor="lm")

    # Bottom high/low centered: LV_ALIGN_BOTTOM_MID, 0, -24 (inner bottom y=446 -> baseline ~412)
    d.text((240, 408), rng, font=F30, fill=(255, 243, 220), anchor="mm")
    save_with_bezel(im, filename)


def render_market(name: str, sym: str, badge_txt: str, badge_col, price: str, delta: str, delta_col, filename: str):
    im = Image.new("RGB", (480, 480), C_BG)
    vgrad_card(im, (8, 8, 472, 472), (25, 38, 36), (16, 23, 24), 44, border=(43, 59, 56))
    d = ImageDraw.Draw(im)
    # Row 1: top-left name + sym; top-right dot + badge
    d.text((38, 40), name, font=F36, fill=(245, 243, 236), anchor="lt")
    nw = d.textlength(name, font=F36)
    d.text((38 + nw + 10, 52), sym, font=F24, fill=(140, 152, 150), anchor="lt")
    bw = d.textlength(badge_txt, font=F24)
    d.ellipse([442 - bw - 18, 52, 442 - bw - 8, 62], fill=badge_col)
    d.text((442, 46), badge_txt, font=F24, fill=badge_col, anchor="rt")

    # Center hero price: LV_ALIGN_CENTER, 0, -14 -> (240, 226)
    pfont = F56 if len(price) >= 8 else F96
    d.text((240, 226), price, font=pfont, fill=(245, 243, 236), anchor="mm")
    # Center delta below price: LV_ALIGN_CENTER, 0, +68 -> (240, 308)
    d.text((240, 308), delta, font=F36, fill=delta_col, anchor="mm")
    save_with_bezel(im, filename)


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    render_mascot(4, "哈哈~", "01_mascot_happy.png")
    render_mascot(10, "哇！", "02_mascot_surprised.png")
    render_mascot(17, "醒来啦", "02b_mascot_wakeup.png")
    render_mascot(13, "困啦~", "02c_mascot_sleepy.png")
    render_mascot(20, "该休息啦", "02d_mascot_low_battery.png")
    render_weather((30, 116, 207), (122, 73, 20), "26", "晴朗", "最高 28°  最低 19°", "sunny", None, "03_weather_sunny.png")
    render_weather((15, 43, 70), (44, 111, 127), "22", "小雨", "最高 24°  最低 18°", "rainy", "缓存", "04_weather_rainy.png")
    render_market("上证指数", "000001", "实时", C_GREEN, "3342.18", "+28.45 (+0.86%)", C_MKT_RED, "05_market_up.png")
    render_market("腾讯控股", "00700", "实时", C_GREEN, "401.60", "-8.40 (-2.05%)", C_MKT_GREEN, "06_market_down.png")
    render_market("高通", "QCOM", "延迟", C_AMBER, "170.73", "-2.15 (-1.24%)", C_MKT_RED, "06b_market_qcom_down.png")
    print(f"Rendered 10 native 480x480 polish previews into {OUT_DIR}")


if __name__ == "__main__":
    main()
