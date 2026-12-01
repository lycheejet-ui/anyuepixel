#!/usr/bin/env python3
"""Render native 480x480 previews for all 12 redesigned UI screens using Noto Sans SC Medium & SemiBold."""

from __future__ import annotations

import struct
import zlib
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

PROJ_ROOT = Path(__file__).resolve().parents[1]
PACK_PATH = PROJ_ROOT / "main" / "ui" / "assets" / "xiaoxiaxia_pack.bin"
OUT_DIR = Path("/Users/JethroLai/.gemini/antigravity/brain/6abf4447-24f4-48bf-b4a9-cdad533e3da8/previews_v2")

FONT_MED = "/Users/JethroLai/Library/Fonts/NotoSansSC-Medium.ttf"
FONT_SEMI = "/Users/JethroLai/Library/Fonts/NotoSansSC-SemiBold.ttf"

F22 = ImageFont.truetype(FONT_MED, 22)
F24 = ImageFont.truetype(FONT_MED, 24)
F30 = ImageFont.truetype(FONT_MED, 30)
F32 = ImageFont.truetype(FONT_SEMI, 32)
F36 = ImageFont.truetype(FONT_SEMI, 36)
F56 = ImageFont.truetype(FONT_SEMI, 56)
F96 = ImageFont.truetype(FONT_SEMI, 96)

C_BG = (11, 22, 32)
C_SURF = (19, 30, 41)
C_CARD = (22, 36, 51)
C_BDR = (36, 52, 71)
C_TXT = (250, 247, 240)
C_SUB = (212, 223, 229)
C_MUTED = (148, 163, 184)
C_CYAN = (110, 211, 197)
C_MINT = (124, 255, 214)
C_AMBER = (230, 169, 74)
C_GREEN = (77, 196, 150)
C_RED = (237, 0, 6)
C_BTN = (25, 39, 54)
C_BTN_BDR = (43, 64, 86)


def load_xiaoxiaxia_frame(frame_idx: int = 0) -> Image.Image:
    raw = PACK_PATH.read_bytes()
    magic, version, count, w, h, _ = struct.unpack_from("<4sHHHHI", raw, 0)
    assert magic == b"XXXP" and version == 1 and frame_idx < count
    off, comp_sz, raw_sz = struct.unpack_from("<III", raw, 16 + frame_idx * 12)
    dec = zlib.decompress(raw[off:off + comp_sz])
    assert len(dec) == raw_sz
    # RGB565 LE
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            v = struct.unpack_from("<H", dec, (y * w + x) * 2)[0]
            r = ((v >> 11) & 0x1F) * 255 // 31
            g = ((v >> 5) & 0x3F) * 255 // 63
            b = (v & 0x1F) * 255 // 31
            px[x, y] = (r, g, b)
    return im


def new_canvas(bg=C_BG) -> tuple[Image.Image, ImageDraw.ImageDraw]:
    im = Image.new("RGB", (480, 480), bg)
    return im, ImageDraw.Draw(im)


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


def save_preview(im: Image.Image, filename: str):
    mask = Image.new("L", (480, 480), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, 479, 479], radius=52, fill=255)
    out = Image.new("RGB", (480, 480), (0, 0, 0))
    out.paste(im, (0, 0), mask)
    ImageDraw.Draw(out).rounded_rectangle([0, 0, 479, 479], radius=52, outline=(34, 46, 58), width=1)
    out.save(OUT_DIR / filename)


def draw_header(d: ImageDraw.ImageDraw, title_txt: str, right_switch: bool | None = None):
    # Back button 96x58 inset cleanly inside R52 rounded bezel
    d.rounded_rectangle([24, 17, 24 + 96, 17 + 58], radius=16, fill=C_BTN, outline=C_BTN_BDR, width=1)
    d.text((24 + 48, 17 + 29), "返回", font=F30, fill=C_TXT, anchor="mm")
    d.text((240, 46), title_txt, font=F36, fill=C_TXT, anchor="mm")
    if right_switch is not None:
        sx, sy, sw, sh = 380, 24, 76, 44
        d.rounded_rectangle([sx, sy, sx + sw, sy + sh], radius=22,
                            fill=C_CYAN if right_switch else (40, 56, 72))
        kx = sx + sw - 40 if right_switch else sx + 4
        d.ellipse([kx, sy + 4, kx + 36, sy + 40], fill=(255, 255, 255))


def draw_switch(d: ImageDraw.ImageDraw, x: int, y: int, checked: bool, active_col=C_CYAN):
    sw, sh = 76, 44
    d.rounded_rectangle([x, y, x + sw, y + sh], radius=22,
                        fill=active_col if checked else (40, 56, 72))
    kx = x + sw - 40 if checked else x + 4
    d.ellipse([kx, y + 4, kx + 36, y + 40], fill=(255, 255, 255))


def draw_row(d: ImageDraw.ImageDraw, y: int, left: str, right: str, right_col=C_CYAN, h: int = 78):
    d.rounded_rectangle([20, y, 460, y + h], radius=20, fill=C_SURF, outline=C_BDR, width=1)
    d.text((40, y + h // 2), left, font=F32, fill=C_TXT, anchor="lm")
    d.text((440, y + h // 2), right, font=F30, fill=right_col, anchor="rm")


def render_01_settings_main():
    im, d = new_canvas()
    draw_header(d, "系统设置")
    rows = [
        ("无线网络", "Anyue-5G", C_GREEN),
        ("屏幕亮度", "75%", C_CYAN),
        ("声音与音量", "60%", C_CYAN),
        ("电池与续航", "85% · 充电中", C_MINT),
    ]
    y = 92
    for l, r, c in rows:
        draw_row(d, y, l, r, c, 80)
        y += 98
    save_preview(im, "01_settings_main.png")


def render_02_wifi_list():
    im, d = new_canvas()
    draw_header(d, "无线网络", right_switch=True)
    # Status card (h=94, x=24..456)
    d.rounded_rectangle([24, 88, 456, 182], radius=20, fill=C_SURF, outline=C_BDR, width=1)
    d.text((42, 102), "已连接", font=F32, fill=C_GREEN, anchor="lt")
    d.text((438, 106), "信号 强", font=F24, fill=C_SUB, anchor="rt")
    d.text((42, 146), "Anyue-5G  192.168.1.42", font=F24, fill=C_SUB, anchor="lt")
    # 3 big buttons 72px (w=136)
    btns = [("扫描", (26, 52, 66), C_CYAN), ("断开", C_BTN, (47, 69, 92)), ("忘记", (74, 23, 28), C_RED)]
    for i, (txt, bg, bd) in enumerate(btns):
        bx = 24 + i * 148
        bw = 136
        d.rounded_rectangle([bx, 192, bx + bw, 264], radius=16, fill=bg, outline=bd, width=1)
        d.text((bx + bw // 2, 228), txt, font=F30, fill=C_TXT, anchor="mm")
    d.text((24, 274), "附近网络", font=F24, fill=C_MUTED, anchor="lt")
    aps = [("Anyue-5G", "加密·强", True), ("ChinaNet-2.4G", "加密·中", False)]
    y = 310
    for ssid, meta, cur in aps:
        d.rounded_rectangle([24, y, 456, y + 72], radius=18,
                            fill=(22, 51, 61) if cur else C_SURF,
                            outline=C_CYAN if cur else C_BDR, width=2 if cur else 1)
        d.text((42, y + 36), ssid, font=F30, fill=C_TXT, anchor="lm")
        d.text((438, y + 36), meta, font=F24, fill=C_GREEN if cur else C_MUTED, anchor="rm")
        y += 82
    save_preview(im, "02_wifi_list.png")


def render_03_wifi_password():
    im, d = new_canvas()
    # Header row inset from R52 corners
    d.rounded_rectangle([26, 16, 118, 74], radius=16, fill=C_BTN, outline=(47, 69, 92), width=1)
    d.text((72, 45), "取消", font=F30, fill=C_TXT, anchor="mm")
    d.text((240, 45), "Anyue-5G", font=F30, fill=C_TXT, anchor="mm")
    d.rounded_rectangle([362, 16, 454, 74], radius=16, fill=(30, 77, 62), outline=C_GREEN, width=1)
    d.text((408, 45), "连接", font=F30, fill=C_TXT, anchor="mm")
    # Textarea + mask button
    d.rounded_rectangle([24, 82, 368, 140], radius=16, fill=C_SURF, outline=C_BDR, width=1)
    d.text((42, 111), "••••••••", font=F30, fill=C_TXT, anchor="lm")
    d.rounded_rectangle([376, 82, 456, 140], radius=16, fill=C_BTN, outline=(47, 69, 92), width=1)
    d.text((416, 111), "显", font=F30, fill=C_TXT, anchor="mm")
    # Tabs
    tabs = ["123", "a-m", "n-z", "符号"]
    for i, t in enumerate(tabs):
        x = 24 + i * 110
        act = (i == 1)
        d.rounded_rectangle([x, 148, x + 102, 200], radius=14,
                            fill=(26, 61, 74) if act else (22, 34, 46),
                            outline=C_CYAN if act else C_BDR, width=2 if act else 1)
        d.text((x + 51, 174), t, font=F24, fill=C_TXT, anchor="mm")
    keys = ["a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "大小", "空格", "退格"]
    for i, k in enumerate(keys):
        x = 24 + (i % 4) * 110
        y = 208 + (i // 4) * 63
        bg = (61, 29, 36) if k == "退格" else ((22, 34, 46) if k in ("大小", "空格") else (26, 40, 54))
        bd = (143, 58, 68) if k == "退格" else (47, 68, 89)
        d.rounded_rectangle([x, y, x + 102, y + 56], radius=14, fill=bg, outline=bd, width=1)
        d.text((x + 51, y + 28), k, font=F24 if len(k) > 1 else F32, fill=C_TXT, anchor="mm")
    save_preview(im, "03_wifi_password.png")


def render_04_volume_control():
    im, d = new_canvas()
    draw_header(d, "声音与音量")
    d.text((240, 124), "65%", font=F56, fill=C_CYAN, anchor="mm")
    d.rounded_rectangle([20, 172, 460, 256], radius=22, fill=C_SURF, outline=C_BDR, width=1)
    d.rounded_rectangle([40, 198, 440, 230], radius=16, fill=(35, 51, 68))
    d.rounded_rectangle([40, 198, 300, 230], radius=16, fill=C_CYAN)
    d.ellipse([282, 196, 318, 232], fill=(255, 255, 255), outline=C_CYAN, width=2)
    d.rounded_rectangle([20, 274, 460, 354], radius=20, fill=C_SURF, outline=C_BDR, width=1)
    d.text((40, 314), "静音模式", font=F32, fill=C_TXT, anchor="lm")
    draw_switch(d, 364, 292, False, C_RED)
    for i, txt in enumerate(["音量 -", "音量 +"]):
        x = 20 + i * 228
        d.rounded_rectangle([x, 374, x + 212, 450], radius=20, fill=C_BTN, outline=(47, 69, 92), width=1)
        d.text((x + 106, 412), txt, font=F32, fill=C_TXT, anchor="mm")
    save_preview(im, "04_volume_control.png")


def render_05_brightness_control():
    im, d = new_canvas()
    draw_header(d, "屏幕亮度")
    d.text((240, 128), "75%", font=F56, fill=C_CYAN, anchor="mm")
    d.text((240, 182), "拖动或点按调节亮度", font=F24, fill=C_SUB, anchor="mm")
    d.rounded_rectangle([20, 214, 460, 302], radius=22, fill=C_SURF, outline=C_BDR, width=1)
    d.rounded_rectangle([40, 242, 440, 274], radius=16, fill=(35, 51, 68))
    d.rounded_rectangle([40, 242, 340, 274], radius=16, fill=C_CYAN)
    d.ellipse([322, 240, 358, 276], fill=(255, 255, 255), outline=C_CYAN, width=2)
    for i, txt in enumerate(["-15%", "50%", "+15%"]):
        x = 20 + i * 151
        d.rounded_rectangle([x, 336, x + 138, 416], radius=20, fill=C_BTN, outline=(47, 69, 92), width=1)
        d.text((x + 69, 376), txt, font=F32, fill=C_TXT, anchor="mm")
    save_preview(im, "05_brightness_control.png")


def render_06_battery_page():
    im, d = new_canvas()
    draw_header(d, "电池与续航")
    d.rounded_rectangle([20, 90, 460, 238], radius=24, fill=C_SURF, outline=C_BDR, width=1)
    d.text((40, 162), "85", font=F96, fill=C_MINT, anchor="lm")
    d.text((160, 186), "%", font=F36, fill=C_MINT, anchor="lm")
    d.text((440, 164), "使用电池", font=F30, fill=C_SUB, anchor="rm")
    d.rounded_rectangle([20, 256, 460, 356], radius=22, fill=C_SURF, outline=C_BDR, width=1)
    d.text((40, 270), "预计剩余续航（估算）", font=F24, fill=C_MUTED, anchor="lt")
    d.text((40, 340), "约 4小时20分", font=F32, fill=C_TXT, anchor="lb")
    d.rounded_rectangle([20, 374, 460, 452], radius=20, fill=C_SURF, outline=C_BDR, width=1)
    d.text((40, 413), "电池电压", font=F30, fill=C_SUB, anchor="lm")
    d.text((440, 413), "4.06 V", font=F32, fill=C_CYAN, anchor="rm")
    save_preview(im, "06_battery_page.png")


def render_07_timeout_selection():
    im, d = new_canvas()
    draw_header(d, "自动息屏")
    opts = [("30秒", False), ("1分钟", True), ("2分钟", False), ("3分钟", False)]
    y = 92
    for txt, sel in opts:
        d.rounded_rectangle([20, y, 460, y + 76], radius=20,
                            fill=(22, 52, 63) if sel else C_SURF,
                            outline=C_CYAN if sel else C_BDR, width=2 if sel else 1)
        d.text((42, y + 38), txt, font=F32, fill=C_TXT, anchor="lm")
        if sel:
            d.text((438, y + 38), "当前", font=F30, fill=C_CYAN, anchor="rm")
        y += 92
    save_preview(im, "07_timeout_selection.png")


def render_08_weather_page():
    im, d = new_canvas()
    vgrad_card(im, (8, 8, 472, 472), (30, 116, 207), (122, 73, 20), 44)
    d = ImageDraw.Draw(im)
    d.text((38, 36), "广州", font=F36, fill=C_TXT, anchor="lt")
    d.rounded_rectangle([358, 36, 442, 74], radius=14, fill=(29, 40, 56), outline=C_AMBER, width=1)
    d.text((400, 55), "缓存", font=F24, fill=C_AMBER, anchor="mm")
    d.text((38, 96), "26", font=F96, fill=(255, 255, 255), anchor="lt")
    d.text((158, 102), "°", font=F36, fill=(255, 255, 255), anchor="lt")
    # Sun + Cloud icon + 多云 (lifted from bottom to balance whitespace)
    d.ellipse([58, 284, 80, 306], fill=(255, 213, 90))
    d.rounded_rectangle([42, 296, 86, 314], radius=9, fill=(255, 255, 255))
    d.text((108, 302), "多云", font=F36, fill=C_TXT, anchor="lm")
    d.text((38, 406), "最高 28°  最低 19°", font=F30, fill=(255, 243, 220), anchor="lm")
    save_preview(im, "08_weather_page.png")


def render_09_calendar_page():
    im, d = new_canvas()
    vgrad_card(im, (8, 8, 472, 472), (16, 30, 37), (21, 43, 52), 44, border=(78, 69, 50))
    d = ImageDraw.Draw(im)
    d.text((38, 32), "2026年", font=F30, fill=(159, 179, 188), anchor="lt")
    d.text((38, 70), "12", font=F96, fill=(250, 246, 238), anchor="lt")
    d.text((156, 128), "月", font=F36, fill=(250, 246, 238), anchor="lt")
    d.text((204, 70), "1", font=F96, fill=(250, 246, 238), anchor="lt")
    d.text((262, 128), "日", font=F36, fill=(250, 246, 238), anchor="lt")
    d.text((38, 184), "星期二", font=F36, fill=(226, 198, 141), anchor="lt")
    d.text((38, 234), "丙午年十月廿二", font=F30, fill=(216, 210, 197), anchor="lt")
    d.line([(38, 314), (442, 314)], fill=(39, 62, 71), width=1)
    # 宜 / 忌
    d.rounded_rectangle([38, 338, 92, 384], radius=12, fill=(24, 53, 46), outline=(58, 110, 92), width=1)
    d.text((65, 361), "宜", font=F32, fill=(138, 212, 181), anchor="mm")
    d.text((104, 361), "出行 开市 祈福", font=F30, fill=(231, 239, 234), anchor="lm")
    d.rounded_rectangle([38, 396, 92, 442], radius=12, fill=(58, 33, 34), outline=(118, 60, 57), width=1)
    d.text((65, 419), "忌", font=F32, fill=(224, 135, 123), anchor="mm")
    d.text((104, 419), "动土 安葬", font=F30, fill=(239, 229, 227), anchor="lm")
    save_preview(im, "09_calendar_page.png")


def render_10_market_page():
    im, d = new_canvas()
    vgrad_card(im, (8, 8, 472, 472), (25, 38, 36), (16, 23, 24), 44, border=(43, 59, 56))
    d = ImageDraw.Draw(im)
    d.text((38, 40), "上证指数", font=F36, fill=(245, 243, 236), anchor="lt")
    d.text((196, 52), "000001", font=F24, fill=(140, 152, 150), anchor="lt")
    d.ellipse([348, 52, 358, 62], fill=C_GREEN)
    d.text((366, 46), "实时", font=F24, fill=C_GREEN, anchor="lt")
    d.text((38, 186), "3342.18", font=F96, fill=(245, 243, 236), anchor="lt")
    d.text((38, 378), "+28.45 (+0.86%)", font=F36, fill=(232, 107, 111), anchor="lt")
    save_preview(im, "10_market_page.png")


def render_11_voice_assistant():
    im, d = new_canvas()
    vgrad_card(im, (8, 8, 472, 472), (19, 30, 41), (11, 18, 26), 44, border=C_BDR)
    d = ImageDraw.Draw(im)
    mascot = load_xiaoxiaxia_frame(0).resize((160, 160), Image.Resampling.BILINEAR)
    mask = Image.new("L", (160, 160), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, 159, 159], fill=255)
    im.paste(mascot, (160, 26), mask)
    d.ellipse([159, 25, 321, 187], outline=(34, 54, 72), width=1)
    # Wave bars
    for bx, bh in [(106, 22), (120, 40), (134, 28), (340, 28), (354, 42), (368, 22)]:
        by = 106 - bh // 2
        d.rounded_rectangle([bx, by, bx + 6, by + bh], radius=3, fill=C_CYAN)
    d.text((240, 196), "笑虾虾", font=F36, fill=C_TXT, anchor="mt")
    d.text((240, 250), "广州今天多云转晴，", font=F30, fill=C_TXT, anchor="mt")
    d.text((240, 288), "最高气温 28°C", font=F30, fill=C_TXT, anchor="mt")
    d.rounded_rectangle([104, 370, 376, 450], radius=40, fill=C_RED, outline=(255, 90, 96), width=1)
    d.text((240, 410), "按住说话", font=F32, fill=C_TXT, anchor="mm")
    save_preview(im, "11_voice_assistant.png")


def render_12_mascot_page():
    # Match RGB565-quantized background of 0x0B1620 -> (8, 20, 32) so canvas blends seamlessly
    im, d = new_canvas(bg=(8, 20, 32))
    mascot = load_xiaoxiaxia_frame(0)
    im.paste(mascot, (80, 96))
    # Level pill inset inside R52 rounded bezel
    d.rounded_rectangle([32, 26, 158, 74], radius=18, fill=C_SURF, outline=C_BDR, width=1)
    d.ellipse([48, 45, 58, 55], fill=C_AMBER)
    d.text((66, 50), "Lv.3", font=F30, fill=C_SUB, anchor="lm")
    # Speech bubble inset inside R52 rounded bezel
    d.rounded_rectangle([268, 24, 448, 74], radius=20, fill=C_CARD, outline=(45, 69, 94), width=1)
    d.text((358, 49), "早晨好！", font=F30, fill=C_TXT, anchor="mm")
    save_preview(im, "12_mascot_page.png")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    render_01_settings_main()
    render_02_wifi_list()
    render_03_wifi_password()
    render_04_volume_control()
    render_05_brightness_control()
    render_06_battery_page()
    render_07_timeout_selection()
    render_08_weather_page()
    render_09_calendar_page()
    render_10_market_page()
    render_11_voice_assistant()
    render_12_mascot_page()
    print(f"Rendered 12 native 480x480 previews into {OUT_DIR}")


if __name__ == "__main__":
    main()
