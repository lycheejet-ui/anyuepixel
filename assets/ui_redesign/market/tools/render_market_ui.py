#!/usr/bin/env python3
"""Render all Market UI Redesign (Minimal Premium Stock Widget) 480x480 mockups,
all-states comparison gallery, dark OLED desk preview, and 1:1 typography sheet.

Usage:
  python3 assets/ui_redesign/market/tools/render_market_ui.py
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import re
import shutil
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path("/Users/JethroLai/agy-test/anyuepixel")
REDESIGN_ROOT = REPO_ROOT / "assets" / "ui_redesign"
MK_ROOT = REDESIGN_ROOT / "market"
SOURCE_DIR = MK_ROOT / "source"
SCREENS_DIR = MK_ROOT / "screens"
PREVIEWS_DIR = MK_ROOT / "previews"
TOP_SCREENS_DIR = REDESIGN_ROOT / "screens"

CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

COLOR_RED = "#E86B6F"   # Tasteful coral-red (A-share/HK Up, US Down)
COLOR_GREEN = "#4DC496" # Tasteful jade-green (A-share/HK Down, US Up)
COLOR_FLAT = "#9CA6B0"  # Calm neutral gray (Flat 0.00)


COMMON_CSS = """
  * {
    box-sizing: border-box;
    margin: 0;
    padding: 0;
    -webkit-font-smoothing: antialiased;
  }
  html, body {
    width: 480px;
    height: 480px;
    overflow: hidden;
    background: #0B1620;
    color: #F5F3EC;
    font-family: 'PingFang SC', 'SF Pro Display', 'Noto Sans SC', 'Hiragino Sans GB', sans-serif;
    font-variant-numeric: tabular-nums;
    position: relative;
  }
  .widget-card {
    position: absolute;
    inset: 8px;
    border-radius: 46px;
    overflow: hidden;
    background: linear-gradient(155deg, #192624 0%, #141E1E 54%, #101718 100%);
    border: 1px solid rgba(255, 255, 255, 0.11);
  }
  .dots {
    position: absolute;
    left: 0;
    right: 0;
    bottom: 18px;
    display: flex;
    justify-content: center;
    align-items: center;
    gap: 10px;
    z-index: 30;
  }
  .dot {
    width: 8px;
    height: 8px;
    border-radius: 999px;
    background: rgba(255, 255, 255, 0.28);
  }
  .dot.active {
    width: 24px;
    background: #ED0006;
  }
  .swipe-cue {
    position: absolute;
    left: 50%;
    transform: translateX(-50%);
    bottom: 6px;
    width: 42px;
    height: 4px;
    border-radius: 999px;
    background: rgba(255, 255, 255, 0.22);
    z-index: 30;
  }
"""


def dots_html(active_idx: int = 2) -> str:
    dots = "".join(
        f'<span class="{"dot active" if i == active_idx else "dot"}"></span>'
        for i in range(4)
    )
    return f'<div class="dots">{dots}</div><div class="swipe-cue"></div>'


def wrap_html(title: str, extra_css: str, body_html: str) -> str:
    return f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=480, initial-scale=1.0" />
<title>{title}</title>
<style>
{COMMON_CSS}
{extra_css}
</style>
</head>
<body>
{body_html}
</body>
</html>
"""


def adaptive_price_px(price_str: str) -> int:
    n = len(price_str)
    if n <= 6:
        return 96
    if n == 7:
        return 88
    return 78


def build_stock_html(
    key: str,
    name: str,
    code: str,
    status_text: str,
    status_dot_color: str | None,
    status_text_color: str,
    price: str,
    change_str: str,
    delta_color: str,
) -> str:
    price_px = adaptive_price_px(price)
    dot_html = (
        f'<span class="s-dot" style="background:{status_dot_color};"></span>'
        if status_dot_color
        else ""
    )
    return wrap_html(
        key,
        f"""
        .stock-pad {{
          padding: 40px 34px 58px 34px;
          display: flex;
          flex-direction: column;
          justify-content: space-between;
        }}
        .row1 {{
          display: flex;
          align-items: baseline;
          justify-content: space-between;
          gap: 10px;
        }}
        .id-group {{
          display: flex;
          align-items: baseline;
          gap: 10px;
          min-width: 0;
        }}
        .s-name {{
          font-size: 30px;
          font-weight: 600;
          color: #F5F3EC;
          white-space: nowrap;
        }}
        .s-code {{
          font-size: 24px;
          font-weight: 500;
          color: #8C9896;
          white-space: nowrap;
        }}
        .status {{
          display: inline-flex;
          align-items: center;
          gap: 7px;
          font-size: 20px;
          font-weight: 500;
          color: {status_text_color};
          white-space: nowrap;
          flex-shrink: 0;
        }}
        .s-dot {{
          width: 7px;
          height: 7px;
          border-radius: 999px;
          display: inline-block;
        }}
        .quote-group {{
          margin-top: auto;
        }}
        .price {{
          font-size: {price_px}px;
          font-weight: 300;
          line-height: 1.02;
          letter-spacing: -1.5px;
          color: #F5F3EC;
        }}
        .delta {{
          margin-top: 16px;
          font-size: 34px;
          font-weight: 500;
          line-height: 1.15;
          color: {delta_color};
        }}
        """,
        f"""
        <div class="widget-card stock-pad">
          <div class="row1">
            <div class="id-group">
              <span class="s-name">{name}</span>
              <span class="s-code">{code}</span>
            </div>
            <div class="status">{dot_html}<span>{status_text}</span></div>
          </div>
          <div class="quote-group">
            <div class="price">{price}</div>
            <div class="delta">{change_str}</div>
          </div>
        </div>
        {dots_html(2)}
        """,
    )


def build_keypad_html() -> str:
    return wrap_html(
        "market_keypad",
        """
        .kp-pad {
          padding: 22px 24px 22px 24px;
          display: flex;
          flex-direction: column;
          justify-content: space-between;
        }
        .top {
          display: flex;
          align-items: center;
          justify-content: space-between;
          height: 48px;
        }
        .title {
          font-size: 28px;
          font-weight: 600;
          color: #F5F3EC;
        }
        .cancel {
          min-width: 84px;
          height: 48px;
          padding: 0 18px;
          border-radius: 24px;
          background: rgba(255, 255, 255, 0.08);
          border: 1px solid rgba(255, 255, 255, 0.14);
          display: flex;
          align-items: center;
          justify-content: center;
          font-size: 22px;
          font-weight: 500;
          color: #C7D0CE;
        }
        .digits {
          display: grid;
          grid-template-columns: repeat(6, 1fr);
          gap: 8px;
          height: 64px;
        }
        .slot {
          border-radius: 14px;
          background: rgba(255, 255, 255, 0.06);
          border: 1.5px solid rgba(255, 255, 255, 0.14);
          display: flex;
          align-items: center;
          justify-content: center;
          font-size: 34px;
          font-weight: 500;
          color: #F5F3EC;
        }
        .slot.focus {
          border: 2px solid #ED0006;
          background: rgba(237, 0, 6, 0.12);
        }
        .keypad {
          display: grid;
          grid-template-columns: repeat(3, 1fr);
          gap: 9px;
        }
        .key {
          height: 62px;
          border-radius: 16px;
          background: rgba(255, 255, 255, 0.08);
          border: 1px solid rgba(255, 255, 255, 0.10);
          display: flex;
          align-items: center;
          justify-content: center;
          font-size: 28px;
          font-weight: 600;
          color: #F5F3EC;
        }
        .key.fn {
          background: rgba(255, 255, 255, 0.04);
          font-size: 24px;
          color: #9CA6B0;
        }
        .key.ok {
          background: #ED0006;
          border-color: #FF3B42;
          font-size: 24px;
          font-weight: 600;
          color: #FFFFFF;
        }
        """,
        """
        <div class="widget-card kp-pad">
          <div class="top">
            <div class="title">股票代码</div>
            <div class="cancel">取消</div>
          </div>
          <div class="digits">
            <div class="slot">0</div>
            <div class="slot">0</div>
            <div class="slot">0</div>
            <div class="slot">0</div>
            <div class="slot">0</div>
            <div class="slot focus">1</div>
          </div>
          <div class="keypad">
            <div class="key">1</div>
            <div class="key">2</div>
            <div class="key">3</div>
            <div class="key">4</div>
            <div class="key">5</div>
            <div class="key">6</div>
            <div class="key">7</div>
            <div class="key">8</div>
            <div class="key">9</div>
            <div class="key fn">退格</div>
            <div class="key">0</div>
            <div class="key ok">确定</div>
          </div>
        </div>
        """,
    )


def build_typography_audit_html() -> str:
    return wrap_html(
        "typography_market_480",
        f"""
        .wrap {{
          height: 480px;
          padding: 14px 22px;
          display: flex;
          flex-direction: column;
          justify-content: space-between;
        }}
        .hdr {{
          display: flex;
          align-items: center;
          justify-content: space-between;
          padding-bottom: 6px;
          border-bottom: 1px solid rgba(255, 255, 255, 0.14);
        }}
        .hdr-t {{ font-size: 22px; font-weight: 700; color: #7CFFD6; }}
        .hdr-b {{ font-size: 20px; font-weight: 600; color: #E2C68D; }}
        .row {{ display: flex; align-items: baseline; gap: 12px; }}
        .sz {{ min-width: 58px; font-size: 20px; font-weight: 600; color: #8C9896; }}
        .p96 {{ font-size: 96px; font-weight: 300; line-height: 0.92; color: #F5F3EC; }}
        .p88 {{ font-size: 88px; font-weight: 300; line-height: 0.94; color: #F5F3EC; }}
        .d34r {{ font-size: 34px; font-weight: 500; color: {COLOR_RED}; }}
        .d34g {{ font-size: 34px; font-weight: 500; color: {COLOR_GREEN}; }}
        .n30 {{ font-size: 30px; font-weight: 600; color: #F5F3EC; }}
        .c24 {{ font-size: 24px; font-weight: 500; color: #8C9896; }}
        .s20 {{ font-size: 20px; font-weight: 500; color: #9CA6B0; }}
        """,
        """
        <div class="wrap">
          <div class="hdr">
            <span class="hdr-t">Market 1:1 字体与位数规范</span>
            <span class="hdr-b">≥20px</span>
          </div>
          <div class="row"><span class="sz">96px</span><span class="p96">170.73</span></div>
          <div class="row"><span class="sz">88px</span><span class="p88">3348.26</span></div>
          <div class="row"><span class="sz">34px</span><span class="d34r">+28.45 (+0.86%)</span></div>
          <div class="row"><span class="sz">34px</span><span class="d34g">−35.86 (−1.07%)</span></div>
          <div class="row"><span class="sz">30/24</span><span class="n30">上证指数</span><span class="c24">000001 · QCOM</span></div>
          <div class="row"><span class="sz">20px</span><span class="s20">● 实时  ● 延迟  休市  ● 缓存</span></div>
        </div>
        """,
    )


STOCK_CASES = [
    (
        "market_sse_up",
        "上证指数 000001 · A股红涨（实时）",
        "上证指数",
        "000001",
        "实时",
        COLOR_GREEN,
        "#A3B2AE",
        "3348.26",
        "+28.45 (+0.86%)",
        COLOR_RED,
    ),
    (
        "market_sse_down",
        "上证指数 000001 · A股绿跌（延迟）",
        "上证指数",
        "000001",
        "延迟",
        "#E6A94A",
        "#D8B46C",
        "3312.40",
        "−35.86 (−1.07%)",
        COLOR_GREEN,
    ),
    (
        "market_sse_flat",
        "上证指数 000001 · 平盘灰（休市）",
        "上证指数",
        "000001",
        "休市",
        None,
        "#8C9896",
        "3320.00",
        "0.00 (0.00%)",
        COLOR_FLAT,
    ),
    (
        "market_qcom_down",
        "高通 QCOM · 美股红跌（参考对照）",
        "高通",
        "QCOM",
        "实时",
        COLOR_GREEN,
        "#A3B2AE",
        "170.73",
        "−2.15 (−1.24%)",
        COLOR_RED,
    ),
    (
        "market_qcom_up",
        "高通 QCOM · 美股绿涨（实时）",
        "高通",
        "QCOM",
        "实时",
        COLOR_GREEN,
        "#A3B2AE",
        "174.92",
        "+2.04 (+1.18%)",
        COLOR_GREEN,
    ),
    (
        "market_hk_up",
        "腾讯控股 00700 · 港股红涨（延迟）",
        "腾讯控股",
        "00700",
        "延迟",
        "#E6A94A",
        "#D8B46C",
        "412.60",
        "+6.40 (+1.58%)",
        COLOR_RED,
    ),
    (
        "market_cached_offline",
        "上证指数 000001 · 缓存/离线态",
        "上证指数",
        "000001",
        "缓存",
        "#E6A94A",
        "#D8B46C",
        "3348.26",
        "+28.45 (+0.86%)",
        COLOR_RED,
    ),
]


def render_with_chrome(input_path: Path, output_png: Path, w: int, h: int) -> None:
    cmd = [
        CHROME_BIN,
        "--headless=new",
        "--disable-gpu",
        "--hide-scrollbars",
        "--force-device-scale-factor=1",
        f"--window-size={w},{h}",
        f"--screenshot={output_png}",
        input_path.as_uri(),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    if res.returncode != 0 or not output_png.is_file():
        raise RuntimeError(
            f"Chrome render failed for {input_path.name}: rc={res.returncode}\n{res.stderr}"
        )


def pick_font(size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    for path in (
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf",
    ):
        if Path(path).is_file():
            try:
                return ImageFont.truetype(path, size=size)
            except OSError:
                continue
    return ImageFont.load_default()


def compose_previews() -> None:
    title_font = pick_font(30)
    label_font = pick_font(22)
    small_font = pick_font(19)

    # 1. All-States Gallery (4x2 at exact 1:1 480x480)
    items = [(k, lbl) for (k, lbl, *_rest) in STOCK_CASES] + [
        ("market_keypad", "代码输入 · 点击首行弹出（锁横滑）")
    ]
    cols, rows = 4, 2
    gx, gy = 32, 138
    gap_x, gap_y = 28, 56
    w = gx * 2 + cols * 480 + (cols - 1) * gap_x
    h = gy + rows * 480 + (rows - 1) * gap_y + 42
    gal = Image.new("RGB", (w, h), (7, 13, 20))
    draw = ImageDraw.Draw(gal)
    draw.text(
        (gx, 22),
        "Market 股票行情 · 极简三行小组件全状态总览（1:1 480×480 原生像素）",
        fill=(248, 250, 252),
        font=title_font,
    )
    draw.text(
        (gx, 62),
        "A股/港股：红涨绿跌    |    美股：绿涨红跌    |    平盘：中性灰    |    无K线 · 无杂项指标",
        fill=(148, 163, 184),
        font=small_font,
    )
    for idx, (key, cap) in enumerate(items):
        r, c = divmod(idx, cols)
        x = gx + c * (480 + gap_x)
        y = gy + r * (480 + gap_y)
        draw.text((x, y - 30), cap, fill=(203, 213, 225), font=label_font)
        draw.rectangle([x - 2, y - 2, x + 481, y + 481], outline=(54, 83, 116), width=2)
        tile = Image.open(SCREENS_DIR / f"{key}.png").convert("RGB")
        gal.paste(tile, (x, y))
    gal.save(PREVIEWS_DIR / "market_states_gallery.png")

    # 2. Dark OLED Physical Bezel 1:1 Preview (SSE:000001 + QCOM)
    sse_img = Image.open(SCREENS_DIR / "market_sse_up.png").convert("RGB")
    qcom_img = Image.open(SCREENS_DIR / "market_qcom_down.png").convert("RGB")
    bw, bh = 1220, 720
    dev = Image.new("RGB", (bw, bh), (6, 9, 14))
    dd = ImageDraw.Draw(dev)
    dd.text(
        (48, 28),
        "2.16 英寸 AMOLED 深色真机模拟预览（1:1 480×480 原生像素）",
        fill=(248, 250, 252),
        font=title_font,
    )
    dd.text(
        (48, 68),
        "左侧：默认上证指数 000001（A股红涨）      右侧：高通 QCOM（美股红跌 · 呼应参考排版）",
        fill=(148, 163, 184),
        font=small_font,
    )
    for idx, (im, cap) in enumerate([(sse_img, "上证指数 · A股红涨"), (qcom_img, "高通 QCOM · 美股红跌")]):
        bx = 54 + idx * 576
        by = 114
        dd.rounded_rectangle([bx, by, bx + 536, by + 536], radius=64, fill=(18, 21, 28), outline=(52, 58, 70), width=3)
        dd.rounded_rectangle([bx + 14, by + 14, bx + 522, by + 522], radius=54, fill=(5, 7, 10))
        dev.paste(im, (bx + 28, by + 28))
        dd.text((bx + 160, by + 554), cap, fill=(226, 232, 240), font=label_font)
    dev.save(PREVIEWS_DIR / "device_preview_dark_oled.png")


def audit_outputs(screens: dict[str, tuple[str, Path]]) -> None:
    for key, (html, out_png) in screens.items():
        matches = [float(m) for m in re.findall(r"font-size:\s*(\d+(?:\.\d+)?)px", html)]
        if not matches:
            raise AssertionError(f"No font-size found in {key}")
        min_px = min(matches)
        if min_px < 20.0:
            raise AssertionError(f"{key} violates >=20px font rule: {min_px}px")
        if not out_png.is_file():
            raise AssertionError(f"Missing {out_png}")
        with Image.open(out_png) as im:
            if im.size != (480, 480):
                raise AssertionError(f"{out_png} size {im.size} != (480, 480)")
        print(f"[PASS] {out_png.relative_to(REPO_ROOT)}  size=480x480  min_font={min_px:g}px  bytes={out_png.stat().st_size}")

    for p in (
        PREVIEWS_DIR / "market_states_gallery.png",
        PREVIEWS_DIR / "device_preview_dark_oled.png",
        TOP_SCREENS_DIR / "03_market_main.png",
        TOP_SCREENS_DIR / "03_market_qcom.png",
        TOP_SCREENS_DIR / "03_market_keypad_v2.png",
    ):
        if not p.is_file():
            raise AssertionError(f"Missing {p}")
        with Image.open(p) as im:
            print(f"[PASS] {p.relative_to(REPO_ROOT)}  size={im.size[0]}x{im.size[1]}  bytes={p.stat().st_size}")


def main() -> int:
    for d in (SOURCE_DIR, SCREENS_DIR, PREVIEWS_DIR, TOP_SCREENS_DIR):
        d.mkdir(parents=True, exist_ok=True)

    screens: dict[str, tuple[str, Path]] = {}
    for key, _lbl, name, code, st_txt, st_dot, st_col, price, delta, dcol in STOCK_CASES:
        screens[key] = (
            build_stock_html(key, name, code, st_txt, st_dot, st_col, price, delta, dcol),
            SCREENS_DIR / f"{key}.png",
        )
    screens["market_keypad"] = (build_keypad_html(), SCREENS_DIR / "market_keypad.png")
    screens["typography_market_480"] = (
        build_typography_audit_html(),
        PREVIEWS_DIR / "typography_market_480.png",
    )

    jobs: list[tuple[Path, Path]] = []
    for key, (html, out_png) in screens.items():
        src = SOURCE_DIR / f"{key}.html"
        src.write_text(html, encoding="utf-8")
        jobs.append((src, out_png))

    with ThreadPoolExecutor(max_workers=4) as pool:
        futs = [pool.submit(render_with_chrome, inp, out, 480, 480) for inp, out in jobs]
        for fut in as_completed(futs):
            fut.result()

    compose_previews()
    shutil.copy2(SCREENS_DIR / "market_sse_up.png", TOP_SCREENS_DIR / "03_market_main.png")
    shutil.copy2(SCREENS_DIR / "market_qcom_down.png", TOP_SCREENS_DIR / "03_market_qcom.png")
    shutil.copy2(SCREENS_DIR / "market_keypad.png", TOP_SCREENS_DIR / "03_market_keypad_v2.png")
    audit_outputs(screens)
    return 0


if __name__ == "__main__":
    sys.exit(main())
