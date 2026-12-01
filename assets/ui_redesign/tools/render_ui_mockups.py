#!/usr/bin/env python3
"""Render all ANYUE Pixel Buddy 480x480 AMOLED UI mockups, typography audit,
interaction flow diagram, and 1:1 showcase boards.

Usage:
  python3 assets/ui_redesign/tools/render_ui_mockups.py
"""

from __future__ import annotations

import base64
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import re
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path("/Users/JethroLai/agy-test/anyuepixel")
REDESIGN_ROOT = REPO_ROOT / "assets" / "ui_redesign"
SOURCE_DIR = REDESIGN_ROOT / "source"
SCREENS_DIR = REDESIGN_ROOT / "screens"
DIAGRAMS_DIR = REDESIGN_ROOT / "diagrams"
PREVIEWS_DIR = REDESIGN_ROOT / "previews"

CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
MASCOT_HAPPY_PNG = REPO_ROOT / "assets" / "mascot" / "xiaoxiaxia" / "static" / "happy.png"


def load_happy_data_uri() -> str:
    if not MASCOT_HAPPY_PNG.is_file():
        raise FileNotFoundError(f"Missing Part A mascot asset: {MASCOT_HAPPY_PNG}")
    raw = MASCOT_HAPPY_PNG.read_bytes()
    b64 = base64.b64encode(raw).decode("ascii")
    return f"data:image/png;base64,{b64}"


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
    color: #F8FAFC;
    font-family: 'PingFang SC', 'Noto Sans SC', 'Hiragino Sans GB', 'Helvetica Neue', sans-serif;
    font-variant-numeric: tabular-nums;
    position: relative;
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
    z-index: 20;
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
    z-index: 20;
  }
"""


def dots_html(active_idx: int) -> str:
    dots = []
    for i in range(4):
        cls = "dot active" if i == active_idx else "dot"
        dots.append(f'<span class="{cls}"></span>')
    return f'<div class="dots">{"".join(dots)}</div><div class="swipe-cue"></div>'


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


def build_screens(happy_uri: str) -> dict[str, tuple[str, int, int, Path]]:
    """Return mapping key -> (html_content, w, h, output_png_path)."""
    screens: dict[str, tuple[str, int, int, Path]] = {}

    # 1A. Mascot Home
    screens["01_mascot_home"] = (
        wrap_html(
            "01_mascot_home",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 50% 50%, rgba(237, 0, 6, 0.10) 0%, rgba(16, 36, 56, 0.48) 44%, #0B1620 74%);
            }
            .lv-pill {
              position: absolute;
              top: 22px;
              left: 22px;
              height: 48px;
              padding: 0 18px;
              border-radius: 24px;
              background: rgba(255, 255, 255, 0.08);
              border: 1.5px solid rgba(255, 255, 255, 0.14);
              display: flex;
              align-items: center;
              gap: 10px;
              font-size: 22px;
              font-weight: 600;
              color: #FDE68A;
              z-index: 10;
            }
            .lv-dot {
              width: 10px;
              height: 10px;
              border-radius: 999px;
              background: #FBBF24;
            }
            .mascot-wrap {
              position: absolute;
              top: 64px;
              left: 66px;
              width: 348px;
              height: 348px;
              display: flex;
              align-items: center;
              justify-content: center;
              z-index: 5;
            }
            .mascot-img {
              width: 348px;
              height: 348px;
              object-fit: contain;
              display: block;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="lv-pill"><span class="lv-dot"></span><span>Lv.3</span></div>
            <div class="mascot-wrap">
              <img class="mascot-img" src="{happy_uri}" alt="笑虾虾" />
            </div>
            {dots_html(0)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "01_mascot_home.png",
    )

    # 1B. Mascot Tap + Short Speech Bubble
    screens["01_mascot_bubble"] = (
        wrap_html(
            "01_mascot_bubble",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 48% 54%, rgba(251, 148, 118, 0.14) 0%, rgba(16, 36, 56, 0.50) 45%, #0B1620 75%);
            }
            .tap-ring {
              position: absolute;
              top: 86px;
              left: 74px;
              width: 332px;
              height: 332px;
              border-radius: 999px;
              border: 2px solid rgba(251, 148, 118, 0.28);
            }
            .lv-pill {
              position: absolute;
              top: 22px;
              left: 22px;
              height: 48px;
              padding: 0 18px;
              border-radius: 24px;
              background: rgba(255, 255, 255, 0.08);
              border: 1.5px solid rgba(255, 255, 255, 0.14);
              display: flex;
              align-items: center;
              gap: 10px;
              font-size: 22px;
              font-weight: 600;
              color: #FDE68A;
              z-index: 10;
            }
            .lv-dot {
              width: 10px;
              height: 10px;
              border-radius: 999px;
              background: #FBBF24;
            }
            .bubble {
              position: absolute;
              top: 24px;
              right: 24px;
              padding: 12px 24px;
              border-radius: 26px 26px 26px 6px;
              background: rgba(18, 34, 52, 0.96);
              border: 2px solid #E54042;
              font-size: 28px;
              font-weight: 700;
              color: #F8FAFC;
              z-index: 15;
            }
            .mascot-wrap {
              position: absolute;
              top: 84px;
              left: 70px;
              width: 332px;
              height: 332px;
              z-index: 5;
            }
            .mascot-img {
              width: 332px;
              height: 332px;
              object-fit: contain;
              display: block;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="tap-ring"></div>
            <div class="lv-pill"><span class="lv-dot"></span><span>Lv.3</span></div>
            <div class="bubble">早晨好</div>
            <div class="mascot-wrap">
              <img class="mascot-img" src="{happy_uri}" alt="笑虾虾" />
            </div>
            {dots_html(0)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "01_mascot_bubble.png",
    )

    # 2A. Clock & Weather
    sun_cloud_svg = """
    <svg width="82" height="82" viewBox="0 0 82 82" fill="none">
      <circle cx="31" cy="29" r="14" fill="#FBBF24"/>
      <path d="M31 7V11M31 47V51M9 29H13M49 29H53M15.4 13.4L18.3 16.3M43.7 41.7L46.6 44.6M46.6 13.4L43.7 16.3M18.3 41.7L15.4 44.6" stroke="#FBBF24" stroke-width="3.5" stroke-linecap="round"/>
      <path d="M26 62H61C67.6274 62 73 56.6274 73 50C73 43.9277 68.4883 38.9096 62.6335 38.1112C60.6295 30.5625 53.7524 25 45.5 25C35.835 25 28 32.835 28 42.5C28 43.091 28.0293 43.6752 28.0865 44.2512C22.4265 45.2227 18 50.1516 18 56C18 59.3137 21.6863 62 26 62Z" fill="#E2E8F0"/>
    </svg>
    """
    pin_svg = """
    <svg width="24" height="24" viewBox="0 0 24 24" fill="none">
      <path d="M12 21C12 21 18.5 14.8 18.5 9.8C18.5 6.04446 15.5899 3 12 3C8.41015 3 5.5 6.04446 5.5 9.8C5.5 14.8 12 21 12 21Z" fill="#ED0006"/>
      <circle cx="12" cy="9.8" r="2.6" fill="#0B1620"/>
    </svg>
    """
    screens["02_clock_weather"] = (
        wrap_html(
            "02_clock_weather",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 50% 25%, rgba(56, 189, 248, 0.08) 0%, #0B1620 65%);
            }
            .main {
              position: relative;
              z-index: 5;
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 52px;
            }
            .time {
              font-size: 64px;
              font-weight: 700;
              line-height: 1.05;
              letter-spacing: 3px;
              color: #F8FAFC;
            }
            .date {
              margin-top: 12px;
              font-size: 24px;
              font-weight: 500;
              color: #94A3B8;
            }
            .weather-row {
              margin-top: 46px;
              display: flex;
              align-items: center;
              gap: 24px;
            }
            .temp-col {
              display: flex;
              flex-direction: column;
              align-items: flex-start;
            }
            .temp {
              font-size: 52px;
              font-weight: 700;
              line-height: 1;
              color: #F8FAFC;
            }
            .cond {
              margin-top: 8px;
              font-size: 28px;
              font-weight: 600;
              color: #CBD5E1;
            }
            .city {
              margin-top: 42px;
              display: flex;
              align-items: center;
              gap: 8px;
              font-size: 26px;
              font-weight: 600;
              color: #F8FAFC;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="main">
              <div class="time">09:42</div>
              <div class="date">12月1日 周二</div>
              <div class="weather-row">
                {sun_cloud_svg}
                <div class="temp-col">
                  <div class="temp">26°</div>
                  <div class="cond">多云</div>
                </div>
              </div>
              <div class="city">{pin_svg}<span>广州</span></div>
            </div>
            {dots_html(1)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "02_clock_weather.png",
    )

    # 2B. Clock & Weather Offline / Cached
    cloud_cache_svg = """
    <svg width="82" height="82" viewBox="0 0 82 82" fill="none">
      <path d="M24 58H59C65.6274 58 71 52.6274 71 46C71 39.9277 66.4883 34.9096 60.6335 34.1112C58.6295 26.5625 51.7524 21 43.5 21C33.835 21 26 28.835 26 38.5C26 39.091 26.0293 39.6752 26.0865 40.2512C20.4265 41.2227 16 46.1516 16 52C16 55.3137 19.6863 58 24 58Z" fill="#64748B"/>
    </svg>
    """
    screens["02_clock_weather_offline"] = (
        wrap_html(
            "02_clock_weather_offline",
            """
            .badge {
              position: absolute;
              top: 22px;
              right: 22px;
              height: 40px;
              padding: 0 16px;
              border-radius: 20px;
              background: rgba(245, 158, 11, 0.16);
              border: 1.5px solid rgba(245, 158, 11, 0.55);
              display: flex;
              align-items: center;
              gap: 8px;
              font-size: 20px;
              font-weight: 600;
              color: #FBBF24;
              z-index: 10;
            }
            .badge-dot {
              width: 8px;
              height: 8px;
              border-radius: 999px;
              background: #F59E0B;
            }
            .main {
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 66px;
            }
            .time {
              font-size: 64px;
              font-weight: 700;
              line-height: 1.05;
              letter-spacing: 3px;
              color: #F8FAFC;
            }
            .date {
              margin-top: 12px;
              font-size: 24px;
              font-weight: 500;
              color: #94A3B8;
            }
            .weather-row {
              margin-top: 42px;
              display: flex;
              align-items: center;
              gap: 24px;
              opacity: 0.82;
            }
            .temp-col {
              display: flex;
              flex-direction: column;
              align-items: flex-start;
            }
            .temp {
              font-size: 52px;
              font-weight: 700;
              line-height: 1;
              color: #CBD5E1;
            }
            .cond {
              margin-top: 8px;
              font-size: 28px;
              font-weight: 600;
              color: #94A3B8;
            }
            .city {
              margin-top: 40px;
              font-size: 22px;
              font-weight: 500;
              color: #F59E0B;
            }
            """,
            f"""
            <div class="badge"><span class="badge-dot"></span><span>离线缓存</span></div>
            <div class="main">
              <div class="time">09:42</div>
              <div class="date">12月1日 周二</div>
              <div class="weather-row">
                {cloud_cache_svg}
                <div class="temp-col">
                  <div class="temp">26°</div>
                  <div class="cond">多云</div>
                </div>
              </div>
              <div class="city">广州 · 未连接网络</div>
            </div>
            {dots_html(1)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "02_clock_weather_offline.png",
    )

    # 3A. Market Live (A-share Red Up)
    screens["03_market_index"] = (
        wrap_html(
            "03_market_index",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 50% 52%, rgba(255, 77, 87, 0.08) 0%, #0B1620 66%);
            }
            .header {
              position: relative;
              z-index: 5;
              padding: 28px 26px 0 26px;
              display: flex;
              align-items: flex-start;
              justify-content: space-between;
            }
            .name {
              font-size: 32px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .code {
              margin-top: 4px;
              font-size: 22px;
              font-weight: 500;
              color: #94A3B8;
            }
            .switch-btn {
              min-width: 92px;
              height: 48px;
              padding: 0 20px;
              border-radius: 24px;
              background: rgba(255, 255, 255, 0.09);
              border: 1.5px solid rgba(255, 255, 255, 0.18);
              display: flex;
              align-items: center;
              justify-content: center;
              font-size: 22px;
              font-weight: 600;
              color: #F8FAFC;
            }
            .center {
              position: relative;
              z-index: 5;
              margin-top: 52px;
              display: flex;
              flex-direction: column;
              align-items: center;
            }
            .price {
              font-size: 62px;
              font-weight: 700;
              line-height: 1.05;
              color: #F8FAFC;
            }
            .delta {
              margin-top: 18px;
              font-size: 30px;
              font-weight: 700;
              color: #FF4D57;
            }
            .status-pill {
              margin-top: 50px;
              height: 44px;
              padding: 0 20px;
              border-radius: 22px;
              background: rgba(46, 229, 157, 0.12);
              border: 1px solid rgba(46, 229, 157, 0.35);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 22px;
              font-weight: 600;
              color: #2EE59D;
            }
            .live-dot {
              width: 10px;
              height: 10px;
              border-radius: 999px;
              background: #2EE59D;
            }
            .ts {
              color: #CBD5E1;
              font-weight: 500;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="header">
              <div>
                <div class="name">上证指数</div>
                <div class="code">SSE:000001</div>
              </div>
              <div class="switch-btn">换股</div>
            </div>
            <div class="center">
              <div class="price">3348.26</div>
              <div class="delta">▲ +28.45 &nbsp;&nbsp;+0.86%</div>
              <div class="status-pill">
                <span class="live-dot"></span>
                <span>实时</span>
                <span class="ts">14:32</span>
              </div>
            </div>
            {dots_html(2)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "03_market_index.png",
    )

    # 3B. Market Delayed (A-share Green Down + Delayed Badge)
    screens["03_market_delayed"] = (
        wrap_html(
            "03_market_delayed",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 50% 52%, rgba(46, 229, 157, 0.08) 0%, #0B1620 66%);
            }
            .header {
              position: relative;
              z-index: 5;
              padding: 28px 26px 0 26px;
              display: flex;
              align-items: flex-start;
              justify-content: space-between;
            }
            .name {
              font-size: 32px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .code {
              margin-top: 4px;
              font-size: 22px;
              font-weight: 500;
              color: #94A3B8;
            }
            .switch-btn {
              min-width: 92px;
              height: 48px;
              padding: 0 20px;
              border-radius: 24px;
              background: rgba(255, 255, 255, 0.09);
              border: 1.5px solid rgba(255, 255, 255, 0.18);
              display: flex;
              align-items: center;
              justify-content: center;
              font-size: 22px;
              font-weight: 600;
              color: #F8FAFC;
            }
            .center {
              position: relative;
              z-index: 5;
              margin-top: 52px;
              display: flex;
              flex-direction: column;
              align-items: center;
            }
            .price {
              font-size: 62px;
              font-weight: 700;
              line-height: 1.05;
              color: #F8FAFC;
            }
            .delta {
              margin-top: 18px;
              font-size: 30px;
              font-weight: 700;
              color: #2EE59D;
            }
            .status-pill {
              margin-top: 50px;
              height: 44px;
              padding: 0 20px;
              border-radius: 22px;
              background: rgba(245, 158, 11, 0.14);
              border: 1.5px solid rgba(245, 158, 11, 0.45);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 20px;
              font-weight: 600;
              color: #FBBF24;
            }
            .delay-dot {
              width: 10px;
              height: 10px;
              border-radius: 999px;
              background: #F59E0B;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="header">
              <div>
                <div class="name">贵州茅台</div>
                <div class="code">SSE:600519</div>
              </div>
              <div class="switch-btn">换股</div>
            </div>
            <div class="center">
              <div class="price">1528.40</div>
              <div class="delta">▼ -19.80 &nbsp;&nbsp;-1.28%</div>
              <div class="status-pill">
                <span class="delay-dot"></span>
                <span>延迟行情 · 14:15</span>
              </div>
            </div>
            {dots_html(2)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "03_market_delayed.png",
    )

    # 3C. Market 6-Digit Keypad Input
    screens["03_market_keypad"] = (
        wrap_html(
            "03_market_keypad",
            """
            .wrap {
              height: 480px;
              padding: 18px 20px 18px 20px;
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
              font-weight: 700;
              color: #F8FAFC;
            }
            .cancel {
              min-width: 84px;
              height: 48px;
              padding: 0 18px;
              border-radius: 24px;
              background: rgba(255, 255, 255, 0.09);
              border: 1.5px solid rgba(255, 255, 255, 0.16);
              display: flex;
              align-items: center;
              justify-content: center;
              font-size: 22px;
              font-weight: 600;
              color: #CBD5E1;
            }
            .digits {
              display: grid;
              grid-template-columns: repeat(6, 1fr);
              gap: 8px;
              height: 66px;
            }
            .slot {
              border-radius: 14px;
              background: rgba(255, 255, 255, 0.07);
              border: 1.5px solid rgba(255, 255, 255, 0.16);
              display: flex;
              align-items: center;
              justify-content: center;
              font-size: 36px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .slot.focus {
              border: 2px solid #ED0006;
              background: rgba(237, 0, 6, 0.12);
            }
            .keypad {
              display: grid;
              grid-template-columns: repeat(3, 1fr);
              gap: 10px;
            }
            .key {
              height: 68px;
              border-radius: 16px;
              background: rgba(255, 255, 255, 0.09);
              border: 1px solid rgba(255, 255, 255, 0.12);
              display: flex;
              align-items: center;
              justify-content: center;
              font-size: 30px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .key.fn {
              background: rgba(255, 255, 255, 0.05);
              font-size: 26px;
              color: #CBD5E1;
            }
            .key.ok {
              background: #ED0006;
              border-color: #FF3B42;
              font-size: 26px;
              color: #FFFFFF;
            }
            """,
            """
            <div class="wrap">
              <div class="top">
                <div class="title">输入代码</div>
                <div class="cancel">取消</div>
              </div>
              <div class="digits">
                <div class="slot">6</div>
                <div class="slot">0</div>
                <div class="slot">0</div>
                <div class="slot">5</div>
                <div class="slot">1</div>
                <div class="slot focus">9</div>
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
        ),
        480,
        480,
        SCREENS_DIR / "03_market_keypad.png",
    )

    mic_svg = """
    <svg width="68" height="68" viewBox="0 0 64 64" fill="none">
      <rect x="23" y="10" width="18" height="28" rx="9" fill="#FFFFFF"/>
      <path d="M14 31C14 40.9411 22.0589 49 32 49C41.9411 49 50 40.9411 50 31" stroke="#FFFFFF" stroke-width="4.5" stroke-linecap="round"/>
      <path d="M32 49V56M23 56H41" stroke="#FFFFFF" stroke-width="4.5" stroke-linecap="round"/>
    </svg>
    """
    wave_svg = """
    <svg width="74" height="74" viewBox="0 0 64 64" fill="none">
      <rect x="11" y="25" width="6" height="14" rx="3" fill="#FFFFFF"/>
      <rect x="21" y="17" width="6" height="30" rx="3" fill="#FFFFFF"/>
      <rect x="31" y="11" width="6" height="42" rx="3" fill="#FFFFFF"/>
      <rect x="41" y="19" width="6" height="26" rx="3" fill="#FFFFFF"/>
      <rect x="51" y="24" width="6" height="16" rx="3" fill="#FFFFFF"/>
    </svg>
    """

    # 4A. Voice Idle
    screens["04_voice_idle"] = (
        wrap_html(
            "04_voice_idle",
            """
            .main {
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 34px;
            }
            .title {
              font-size: 28px;
              font-weight: 600;
              color: #94A3B8;
            }
            .orb-ring {
              margin-top: 44px;
              width: 196px;
              height: 196px;
              border-radius: 999px;
              background: rgba(237, 0, 6, 0.14);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .orb {
              width: 164px;
              height: 164px;
              border-radius: 999px;
              background: radial-gradient(circle at 35% 30%, #FF3B42, #ED0006 68%, #A80005);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .prompt {
              margin-top: 38px;
              font-size: 32px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .sub {
              margin-top: 10px;
              font-size: 22px;
              font-weight: 500;
              color: #94A3B8;
            }
            """,
            f"""
            <div class="main">
              <div class="title">语音助手</div>
              <div class="orb-ring"><div class="orb">{mic_svg}</div></div>
              <div class="prompt">按住说话</div>
              <div class="sub">松开发送</div>
            </div>
            {dots_html(3)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "04_voice_idle.png",
    )

    # 4B. Voice Listening
    screens["04_voice_listening"] = (
        wrap_html(
            "04_voice_listening",
            """
            .bg-glow {
              position: absolute;
              inset: 0;
              background: radial-gradient(circle at 50% 46%, rgba(237, 0, 6, 0.20) 0%, #0B1620 65%);
            }
            .main {
              position: relative;
              z-index: 5;
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 34px;
            }
            .title {
              font-size: 28px;
              font-weight: 600;
              color: #94A3B8;
            }
            .ring2 {
              margin-top: 26px;
              width: 232px;
              height: 232px;
              border-radius: 999px;
              border: 2px solid rgba(255, 77, 87, 0.25);
              background: rgba(237, 0, 6, 0.08);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .ring1 {
              width: 196px;
              height: 196px;
              border-radius: 999px;
              border: 2px solid rgba(255, 77, 87, 0.45);
              background: rgba(237, 0, 6, 0.18);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .orb {
              width: 158px;
              height: 158px;
              border-radius: 999px;
              background: #ED0006;
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .prompt {
              margin-top: 22px;
              font-size: 32px;
              font-weight: 700;
              color: #FF4D57;
            }
            .sub {
              margin-top: 10px;
              font-size: 22px;
              font-weight: 500;
              color: #94A3B8;
            }
            """,
            f"""
            <div class="bg-glow"></div>
            <div class="main">
              <div class="title">语音助手</div>
              <div class="ring2"><div class="ring1"><div class="orb">{wave_svg}</div></div></div>
              <div class="prompt">正在聆听…</div>
              <div class="sub">松开结束</div>
            </div>
            {dots_html(3)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "04_voice_listening.png",
    )

    # 4C. Voice Thinking
    think_svg = """
    <svg width="168" height="168" viewBox="0 0 168 168" fill="none">
      <circle cx="84" cy="84" r="72" stroke="rgba(255,255,255,0.10)" stroke-width="8"/>
      <path d="M84 12A72 72 0 0 1 156 84" stroke="#ED0006" stroke-width="8" stroke-linecap="round"/>
      <path d="M84 156A72 72 0 0 1 20 118" stroke="#7CFFD6" stroke-width="8" stroke-linecap="round"/>
      <circle cx="56" cy="84" r="8" fill="#F8FAFC"/>
      <circle cx="84" cy="84" r="8" fill="#7CFFD6"/>
      <circle cx="112" cy="84" r="8" fill="#ED0006"/>
    </svg>
    """
    screens["04_voice_thinking"] = (
        wrap_html(
            "04_voice_thinking",
            """
            .main {
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 34px;
            }
            .title {
              font-size: 28px;
              font-weight: 600;
              color: #94A3B8;
            }
            .spinner {
              margin-top: 48px;
            }
            .prompt {
              margin-top: 38px;
              font-size: 32px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .sub {
              margin-top: 14px;
              font-size: 24px;
              font-weight: 500;
              color: #94A3B8;
            }
            """,
            f"""
            <div class="main">
              <div class="title">语音助手</div>
              <div class="spinner">{think_svg}</div>
              <div class="prompt">正在思考…</div>
              <div class="sub">“广州明天天气”</div>
            </div>
            {dots_html(3)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "04_voice_thinking.png",
    )

    # 4D. Voice Answering / Speaking
    speak_svg = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <path d="M4 9.5V14.5H8L13 19V5L8 9.5H4Z" fill="#7CFFD6"/>
      <path d="M16.5 8.5C17.8 9.8 18.5 11.4 18.5 12C18.5 12.6 17.8 14.2 16.5 15.5" stroke="#7CFFD6" stroke-width="2.4" stroke-linecap="round"/>
      <path d="M19.5 6C21.5 8 22.5 10.2 22.5 12C22.5 13.8 21.5 16 19.5 18" stroke="#7CFFD6" stroke-width="2.4" stroke-linecap="round"/>
    </svg>
    """
    small_mic_svg = """
    <svg width="28" height="28" viewBox="0 0 24 24" fill="none">
      <rect x="9" y="3" width="6" height="11" rx="3" fill="#FFFFFF"/>
      <path d="M5 11.5C5 15.366 8.13401 18.5 12 18.5C15.866 18.5 19 15.366 19 11.5" stroke="#FFFFFF" stroke-width="2.4" stroke-linecap="round"/>
      <path d="M12 18.5V21.5M9 21.5H15" stroke="#FFFFFF" stroke-width="2.4" stroke-linecap="round"/>
    </svg>
    """
    screens["04_voice_answering"] = (
        wrap_html(
            "04_voice_answering",
            """
            .main {
              height: 100%;
              display: flex;
              flex-direction: column;
              align-items: center;
              padding-top: 38px;
            }
            .speak-pill {
              height: 46px;
              padding: 0 22px;
              border-radius: 23px;
              background: rgba(124, 255, 214, 0.12);
              border: 1.5px solid rgba(124, 255, 214, 0.35);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 24px;
              font-weight: 600;
              color: #7CFFD6;
            }
            .summary-box {
              margin-top: 56px;
              padding: 0 36px;
              text-align: center;
            }
            .line1 {
              font-size: 32px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .line2 {
              margin-top: 18px;
              font-size: 26px;
              font-weight: 500;
              color: #CBD5E1;
            }
            .ptt-btn {
              margin-top: 66px;
              width: 280px;
              height: 68px;
              border-radius: 34px;
              background: #ED0006;
              display: flex;
              align-items: center;
              justify-content: center;
              gap: 12px;
              font-size: 26px;
              font-weight: 700;
              color: #FFFFFF;
            }
            """,
            f"""
            <div class="main">
              <div class="speak-pill">{speak_svg}<span>正在播报</span></div>
              <div class="summary-box">
                <div class="line1">明天多云 19°~26°</div>
                <div class="line2">体感舒适，无需带伞</div>
              </div>
              <div class="ptt-btn">{small_mic_svg}<span>按住继续说</span></div>
            </div>
            {dots_html(3)}
            """,
        ),
        480,
        480,
        SCREENS_DIR / "04_voice_answering.png",
    )

    # 5. Swipe-Up Settings Overlay
    back_svg = """
    <svg width="28" height="28" viewBox="0 0 24 24" fill="none">
      <path d="M6 9L12 15L18 9" stroke="#F8FAFC" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"/>
    </svg>
    """
    sun_sm = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <circle cx="12" cy="12" r="5" fill="#FBBF24"/>
      <path d="M12 2V4.5M12 19.5V22M2 12H4.5M19.5 12H22M4.9 4.9L6.7 6.7M17.3 17.3L19.1 19.1M19.1 4.9L17.3 6.7M6.7 17.3L4.9 19.1" stroke="#FBBF24" stroke-width="2.2" stroke-linecap="round"/>
    </svg>
    """
    vol_sm = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <path d="M3.5 9.5V14.5H7.5L12.5 19V5L7.5 9.5H3.5Z" fill="#7CFFD6"/>
      <path d="M16.5 8.5C18 10 18.5 11.4 18.5 12C18.5 12.6 18 14 16.5 15.5" stroke="#7CFFD6" stroke-width="2.3" stroke-linecap="round"/>
    </svg>
    """
    wifi_svg = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <path d="M2.5 8.8C7.8 4.2 16.2 4.2 21.5 8.8" stroke="#2EE59D" stroke-width="2.4" stroke-linecap="round"/>
      <path d="M6 12.6C9.4 9.7 14.6 9.7 18 12.6" stroke="#2EE59D" stroke-width="2.4" stroke-linecap="round"/>
      <path d="M9.5 16.4C10.9 15.2 13.1 15.2 14.5 16.4" stroke="#2EE59D" stroke-width="2.4" stroke-linecap="round"/>
      <circle cx="12" cy="19.5" r="1.6" fill="#2EE59D"/>
    </svg>
    """
    sleep_svg = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <path d="M19.5 14.2A7.5 7.5 0 0 1 9.8 4.5A8 8 0 1 0 19.5 14.2Z" stroke="#94A3B8" stroke-width="2.3" stroke-linejoin="round"/>
    </svg>
    """
    bat_svg = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <rect x="3" y="7" width="16" height="10" rx="2.5" stroke="#2EE59D" stroke-width="2.2"/>
      <rect x="5.5" y="9.5" width="9.5" height="5" rx="1" fill="#2EE59D"/>
      <path d="M21 10V14" stroke="#2EE59D" stroke-width="2.4" stroke-linecap="round"/>
    </svg>
    """
    info_svg = """
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none">
      <circle cx="12" cy="12" r="9" stroke="#94A3B8" stroke-width="2.2"/>
      <circle cx="12" cy="8" r="1.3" fill="#94A3B8"/>
      <path d="M12 11.5V16.5" stroke="#94A3B8" stroke-width="2.3" stroke-linecap="round"/>
    </svg>
    """

    screens["05_settings"] = (
        wrap_html(
            "05_settings",
            """
            .pull-bar {
              margin: 10px auto 0 auto;
              width: 48px;
              height: 5px;
              border-radius: 999px;
              background: rgba(255, 255, 255, 0.28);
            }
            .header {
              padding: 8px 20px 10px 20px;
              display: flex;
              align-items: center;
              justify-content: space-between;
            }
            .back-btn {
              width: 56px;
              height: 56px;
              border-radius: 28px;
              background: rgba(255, 255, 255, 0.09);
              border: 1.5px solid rgba(255, 255, 255, 0.16);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .title {
              font-size: 30px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .spacer {
              width: 56px;
              height: 56px;
            }
            .slider-row {
              height: 68px;
              margin: 0 20px 12px 20px;
              padding: 0 18px;
              border-radius: 18px;
              background: rgba(255, 255, 255, 0.06);
              border: 1px solid rgba(255, 255, 255, 0.10);
              display: flex;
              align-items: center;
              gap: 14px;
            }
            .row-lbl {
              font-size: 24px;
              font-weight: 600;
              color: #F8FAFC;
              min-width: 52px;
            }
            .track {
              flex: 1;
              height: 18px;
              border-radius: 9px;
              background: rgba(255, 255, 255, 0.14);
              position: relative;
            }
            .fill-red {
              width: 80%;
              height: 100%;
              border-radius: 9px;
              background: #ED0006;
            }
            .fill-white {
              width: 65%;
              height: 100%;
              border-radius: 9px;
              background: #7CFFD6;
            }
            .knob-red {
              position: absolute;
              left: 80%;
              top: 50%;
              transform: translate(-50%, -50%);
              width: 30px;
              height: 30px;
              border-radius: 999px;
              background: #FFFFFF;
              border: 3px solid #ED0006;
            }
            .knob-mint {
              position: absolute;
              left: 65%;
              top: 50%;
              transform: translate(-50%, -50%);
              width: 30px;
              height: 30px;
              border-radius: 999px;
              background: #FFFFFF;
              border: 3px solid #7CFFD6;
            }
            .row-val {
              min-width: 52px;
              text-align: right;
              font-size: 22px;
              font-weight: 600;
              color: #CBD5E1;
            }
            .grid {
              margin: 0 20px;
              display: grid;
              grid-template-columns: 1fr 1fr;
              gap: 12px;
            }
            .tile {
              height: 102px;
              border-radius: 20px;
              background: rgba(255, 255, 255, 0.06);
              border: 1px solid rgba(255, 255, 255, 0.11);
              padding: 14px 18px;
              display: flex;
              flex-direction: column;
              justify-content: space-between;
            }
            .tile-top {
              display: flex;
              align-items: center;
              justify-content: space-between;
            }
            .tile-lbl {
              font-size: 26px;
              font-weight: 700;
              color: #F8FAFC;
            }
            .tile-val-ok {
              font-size: 20px;
              font-weight: 600;
              color: #2EE59D;
            }
            .tile-val-muted {
              font-size: 20px;
              font-weight: 500;
              color: #94A3B8;
            }
            """,
            f"""
            <div class="pull-bar"></div>
            <div class="header">
              <div class="back-btn">{back_svg}</div>
              <div class="title">系统设置</div>
              <div class="spacer"></div>
            </div>
            <div class="slider-row">
              {sun_sm}
              <span class="row-lbl">亮度</span>
              <div class="track"><div class="fill-red"></div><div class="knob-red"></div></div>
              <span class="row-val">80%</span>
            </div>
            <div class="slider-row">
              {vol_sm}
              <span class="row-lbl">音量</span>
              <div class="track"><div class="fill-white"></div><div class="knob-mint"></div></div>
              <span class="row-val">65%</span>
            </div>
            <div class="grid">
              <div class="tile">
                <div class="tile-top"><span class="tile-lbl">Wi-Fi</span>{wifi_svg}</div>
                <div class="tile-val-ok">已连接</div>
              </div>
              <div class="tile">
                <div class="tile-top"><span class="tile-lbl">息屏</span>{sleep_svg}</div>
                <div class="tile-val-muted">1 分钟</div>
              </div>
              <div class="tile">
                <div class="tile-top"><span class="tile-lbl">电量</span>{bat_svg}</div>
                <div class="tile-val-ok">86% 正常</div>
              </div>
              <div class="tile">
                <div class="tile-top"><span class="tile-lbl">关于</span>{info_svg}</div>
                <div class="tile-val-muted">系统信息</div>
              </div>
            </div>
            """,
        ),
        480,
        480,
        SCREENS_DIR / "05_settings.png",
    )

    # Typography Audit Sheet (True 1:1 480x480)
    screens["typography_audit_480"] = (
        wrap_html(
            "typography_audit_480",
            """
            .wrap {
              height: 480px;
              padding: 16px 22px;
              display: flex;
              flex-direction: column;
              justify-content: space-between;
            }
            .hdr {
              display: flex;
              align-items: center;
              justify-content: space-between;
              padding-bottom: 6px;
              border-bottom: 1px solid rgba(255, 255, 255, 0.14);
            }
            .hdr-title {
              font-size: 22px;
              font-weight: 700;
              color: #7CFFD6;
            }
            .hdr-tag {
              font-size: 20px;
              font-weight: 600;
              color: #ED0006;
            }
            .row {
              display: flex;
              align-items: baseline;
              gap: 14px;
            }
            .sz {
              min-width: 58px;
              font-size: 20px;
              font-weight: 600;
              color: #94A3B8;
            }
            .t64 { font-size: 64px; font-weight: 700; line-height: 1; color: #F8FAFC; }
            .t48 { font-size: 48px; font-weight: 700; line-height: 1.05; color: #F8FAFC; }
            .t32 { font-size: 32px; font-weight: 700; line-height: 1.15; color: #F8FAFC; }
            .t28 { font-size: 28px; font-weight: 600; line-height: 1.2; color: #F8FAFC; }
            .t26 { font-size: 26px; font-weight: 600; line-height: 1.2; color: #E2E8F0; }
            .t24 { font-size: 24px; font-weight: 500; line-height: 1.2; color: #CBD5E1; }
            .t22 { font-size: 22px; font-weight: 500; line-height: 1.2; color: #94A3B8; }
            .t20 { font-size: 20px; font-weight: 600; line-height: 1.2; color: #FBBF24; }
            """,
            """
            <div class="wrap">
              <div class="hdr">
                <span class="hdr-title">1:1 字体验收 (480×480)</span>
                <span class="hdr-tag">下限 20px</span>
              </div>
              <div class="row"><span class="sz">64px</span><span class="t64">09:42</span></div>
              <div class="row"><span class="sz">48px</span><span class="t48">26°  3348.26</span></div>
              <div class="row"><span class="sz">32px</span><span class="t32">笑虾虾 · 上证指数</span></div>
              <div class="row"><span class="sz">28px</span><span class="t28">明天多云，体感舒适</span></div>
              <div class="row"><span class="sz">26px</span><span class="t26">按住说话  系统设置</span></div>
              <div class="row"><span class="sz">24px</span><span class="t24">广州  12月1日 周二</span></div>
              <div class="row"><span class="sz">22px</span><span class="t22">SSE:000001  正在播报</span></div>
              <div class="row"><span class="sz">20px</span><span class="t20">实时 14:32 · 离线缓存（禁&lt;20px）</span></div>
            </div>
            """,
        ),
        480,
        480,
        PREVIEWS_DIR / "typography_audit_480.png",
    )

    return screens


def build_interaction_flow_svg() -> str:
    return """<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="1080" viewBox="0 0 1600 1080">
  <defs>
    <marker id="arrowWhite" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#F8FAFC"/>
    </marker>
    <marker id="arrowWhiteStart" markerWidth="12" markerHeight="12" refX="2" refY="6" orient="auto">
      <path d="M10,2 L2,6 L10,10 Z" fill="#F8FAFC"/>
    </marker>
    <marker id="arrowRed" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#FF4D57"/>
    </marker>
    <marker id="arrowMint" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#7CFFD6"/>
    </marker>
  </defs>

  <rect width="1600" height="1080" fill="#0B1620"/>

  <!-- Header -->
  <text x="64" y="68" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="34" font-weight="700">ANYUE Pixel Buddy · 全屏手势与模块交互流程图</text>
  <text x="64" y="106" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="500">4 个全屏主模块（无 Tab 栏，线性分页不循环） + 任意主页面上滑独立设置层 + 页面内手势优先级锁定</text>

  <!-- Section Badge 1 -->
  <rect x="64" y="142" width="640" height="38" rx="19" fill="#16283D" stroke="#2D4A6B" stroke-width="1.5"/>
  <text x="84" y="168" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">横向线性分页：Δx ≥ 50 px · 方向锁 |Δx| ≥ 1.5|Δy| · 180–240 ms</text>

  <!-- 4 Main Modules -->
  <!-- Card 1: Mascot -->
  <rect x="64" y="206" width="300" height="250" rx="26" fill="#122336" stroke="#ED0006" stroke-width="2.5"/>
  <rect x="86" y="226" width="96" height="32" rx="16" fill="#ED0006"/>
  <text x="134" y="248" text-anchor="middle" fill="#FFFFFF" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="700">开机默认页</text>
  <text x="214" y="294" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">1. 笑虾虾</text>
  <text x="214" y="330" text-anchor="middle" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">6 种情绪动画 · Lv 等级</text>
  <rect x="90" y="356" width="248" height="76" rx="14" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="214" y="387" text-anchor="middle" fill="#FDE68A" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19" font-weight="600">轻触 (&lt;15px)：气泡互动</text>
  <text x="214" y="416" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">摇晃 (IMU)：触发惊喜/交互</text>

  <!-- Arrow 1 <-> 2 -->
  <line x1="376" y1="330" x2="438" y2="330" stroke="#F8FAFC" stroke-width="3" marker-start="url(#arrowWhiteStart)" marker-end="url(#arrowWhite)"/>
  <text x="407" y="308" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">左/右</text>

  <!-- Card 2: Weather & Calendar -->
  <rect x="450" y="206" width="300" height="250" rx="26" fill="#122336" stroke="#365374" stroke-width="2"/>
  <text x="600" y="274" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">2. 天气与日历</text>
  <text x="600" y="312" text-anchor="middle" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">Weather 动态渐变 · 默认广州</text>
  <text x="600" y="342" text-anchor="middle" fill="#E2C68D" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">Calendar 公历 · 农历 · 黄历宜忌</text>
  <rect x="462" y="368" width="276" height="64" rx="14" fill="#0B1620" stroke="#7CFFD6" stroke-width="1.5"/>
  <text x="600" y="396" text-anchor="middle" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">单击屏幕：天气 ↔ 日历切换</text>
  <text x="600" y="421" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="16">180 ms 轻量过渡 · 无 Tab 按钮</text>

  <!-- Arrow 2 <-> 3 -->
  <line x1="762" y1="330" x2="824" y2="330" stroke="#F8FAFC" stroke-width="3" marker-start="url(#arrowWhiteStart)" marker-end="url(#arrowWhite)"/>
  <text x="793" y="308" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">左/右</text>

  <!-- Card 3: Market -->
  <rect x="836" y="206" width="300" height="250" rx="26" fill="#122336" stroke="#365374" stroke-width="2"/>
  <text x="986" y="274" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">3. 股票行情</text>
  <text x="986" y="312" text-anchor="middle" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">三行极简 · 默认 000001</text>
  <text x="986" y="342" text-anchor="middle" fill="#FF4D57" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">A/港红涨绿跌 · 美股绿涨红跌</text>
  <rect x="848" y="368" width="276" height="64" rx="14" fill="#0B1620" stroke="#ED0006" stroke-width="1.5"/>
  <text x="986" y="396" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">点击首行代码 → 代码输入键盘</text>
  <text x="986" y="421" text-anchor="middle" fill="#FF8A8E" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="16">输入时锁定横向滑屏</text>

  <!-- Arrow 3 <-> 4 -->
  <line x1="1148" y1="330" x2="1210" y2="330" stroke="#F8FAFC" stroke-width="3" marker-start="url(#arrowWhiteStart)" marker-end="url(#arrowWhite)"/>
  <text x="1179" y="308" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">左/右</text>

  <!-- Card 4: Voice (笑虾虾) -->
  <rect x="1222" y="206" width="314" height="250" rx="26" fill="#122336" stroke="#365374" stroke-width="2"/>
  <text x="1379" y="274" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">4. 笑虾虾（语音）</text>
  <text x="1379" y="312" text-anchor="middle" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">笑虾虾化身 · 语音优先无转录</text>
  <text x="1379" y="342" text-anchor="middle" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">待机 → 我在听 → 想一想 → 播报</text>
  <rect x="1238" y="368" width="282" height="64" rx="14" fill="#0B1620" stroke="#ED0006" stroke-width="1.5"/>
  <text x="1379" y="396" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">按住说话 / 播报中按住打断</text>
  <text x="1379" y="421" text-anchor="middle" fill="#FF8A8E" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="16">按住期间完全优先于切页手势</text>

  <!-- Vertical Converging Swipe-Up Arrows into Settings -->
  <line x1="214" y1="464" x2="214" y2="520" stroke="#FF4D57" stroke-width="3"/>
  <line x1="600" y1="464" x2="600" y2="520" stroke="#FF4D57" stroke-width="3"/>
  <line x1="986" y1="464" x2="986" y2="520" stroke="#FF4D57" stroke-width="3"/>
  <line x1="1379" y1="464" x2="1379" y2="520" stroke="#FF4D57" stroke-width="3"/>
  <line x1="214" y1="520" x2="1379" y2="520" stroke="#FF4D57" stroke-width="3"/>
  <line x1="740" y1="520" x2="740" y2="578" stroke="#FF4D57" stroke-width="3.5" marker-end="url(#arrowRed)"/>

  <rect x="466" y="500" width="548" height="40" rx="20" fill="#2A1219" stroke="#FF4D57" stroke-width="1.5"/>
  <text x="740" y="527" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">任意主模块向上滑动 (Δy ≥ 60 px) · 180–240 ms 上滑呼出</text>

  <!-- Return Arrow -->
  <line x1="890" y1="582" x2="890" y2="546" stroke="#7CFFD6" stroke-width="3" marker-end="url(#arrowMint)"/>
  <text x="1068" y="572" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">顶部下滑 (Δy ≥ 60 px) 或点击返回 → 原模块</text>

  <!-- Settings Overlay Box -->
  <rect x="140" y="590" width="1320" height="220" rx="28" fill="#13263A" stroke="#7CFFD6" stroke-width="2.5"/>
  <text x="200" y="640" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">独立设置覆盖层（Settings Overlay）</text>
  <text x="740" y="640" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">保留原主模块索引与运行状态 · 不销毁不重建</text>

  <!-- 6 Settings Tiles -->
  <rect x="180" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="275" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">屏幕亮度</text>
  <text x="275" y="732" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">粗滑条拖动</text>

  <rect x="390" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="485" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">音量 / 静音</text>
  <text x="485" y="732" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">滑条 + 一键静音</text>

  <rect x="600" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="695" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">Wi-Fi 网络</text>
  <text x="695" y="732" text-anchor="middle" fill="#2EE59D" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">状态 / 配网入口</text>

  <rect x="810" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="905" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">息屏时间</text>
  <text x="905" y="732" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">大块点击切换</text>

  <rect x="1020" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="1115" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">电量与续航</text>
  <text x="1115" y="732" text-anchor="middle" fill="#2EE59D" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">百分比 · 充电态</text>

  <rect x="1230" y="668" width="190" height="82" rx="16" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="1325" y="704" text-anchor="middle" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">系统信息</text>
  <text x="1325" y="732" text-anchor="middle" fill="#94A3B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">返回图标 ≥56px</text>

  <text x="800" y="788" text-anchor="middle" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">滚动防冲突约束：仅当 scroll_top == 0 时下滑触发关闭；拖动亮度/音量滑条时自动锁定纵横滑动</text>

  <!-- Gesture Priority Strip -->
  <rect x="64" y="846" width="1472" height="190" rx="22" fill="#101E2E" stroke="#2B425C" stroke-width="1.5"/>
  <text x="96" y="886" fill="#F8FAFC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="24" font-weight="700">触摸仲裁优先级矩阵（LVGL 9 Gesture Arbiter）</text>

  <text x="96" y="924" fill="#7CFFD6" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">P0 子控件独占锁</text>
  <text x="310" y="924" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">Voice 按住说话（PRESSED→RELEASED） / Market 6位数字键盘遮罩 / Settings 滑条拖动 → 锁死页面横向/纵向切换</text>

  <text x="96" y="962" fill="#FF4D57" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">P1 方向锁定滑动</text>
  <text x="310" y="962" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">|Δx| ≥ 50 px 且 |Δx| ≥ 1.5|Δy| → 横向切 1 页；|Δy| ≥ 60 px 且 |Δy| ≥ 1.5|Δx| → 呼出/收起 Settings</text>

  <text x="96" y="1000" fill="#FDE68A" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20" font-weight="600">P2 轻触与物理交互</text>
  <text x="310" y="1000" fill="#CBD5E1" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">总位移 &lt; 15 px 释放 → 笑虾虾气泡 / 天气↔日历单击切换 / 换股按钮；IMU 摇晃仅在笑虾虾页响应</text>
</svg>
"""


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
    candidates = [
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf",
    ]
    for path in candidates:
        if Path(path).is_file():
            try:
                return ImageFont.truetype(path, size=size)
            except OSError:
                continue
    return ImageFont.load_default()


def compose_boards() -> None:
    label_font = pick_font(22)
    title_font = pick_font(30)

    # 1. Main 4-Module Horizontal Carousel Strip (native 1:1 480x480 screens)
    four_items = [
        ("01_mascot_home.png", "1. 笑虾虾（默认主页）"),
        ("02_weather_main.png", "2. 天气与日历（单击切日历）"),
        ("03_market_main.png", "3. 股票行情（极简三行）"),
        ("04_voice_v2_idle.png", "4. 笑虾虾语音（按住说话）"),
    ]
    pad_x = 32
    gap_x = 44
    top_y = 88
    bottom_pad = 36
    strip_w = pad_x * 2 + 480 * 4 + gap_x * 3
    strip_h = top_y + 480 + bottom_pad
    strip = Image.new("RGB", (strip_w, strip_h), (7, 13, 20))
    draw = ImageDraw.Draw(strip)
    draw.text(
        (pad_x, 22),
        "ANYUE Pixel Buddy · 四个全屏主模块（1:1 480×480 原生像素，左右线性滑动切换）",
        fill=(248, 250, 252),
        font=title_font,
    )
    for idx, (fname, caption) in enumerate(four_items):
        x = pad_x + idx * (480 + gap_x)
        draw.text((x, 60), caption, fill=(148, 163, 184), font=label_font)
        draw.rectangle([x - 2, top_y - 2, x + 481, top_y + 481], outline=(54, 83, 116), width=2)
        tile = Image.open(SCREENS_DIR / fname).convert("RGB")
        strip.paste(tile, (x, top_y))
        if idx < 3:
            ax = x + 480 + 10
            ay = top_y + 240
            draw.line([ax, ay, ax + 24, ay], fill=(237, 0, 6), width=4)
            draw.polygon([(ax + 24, ay - 7), (ax + 34, ay), (ax + 24, ay + 7)], fill=(237, 0, 6))
    strip.save(PREVIEWS_DIR / "showcase_main_4_modules.png")

    # 2. Complete 4x3 Showcase Grid of all 12 screens at exact 1:1 480x480 scale
    grid_items = [
        ("01_mascot_home.png", "01 笑虾虾 · 默认主视觉"),
        ("01_mascot_bubble.png", "01B 笑虾虾 · 轻触气泡"),
        ("02_weather_main.png", "02 天气与日历 · 天气态"),
        ("02_calendar_main.png", "02B 天气与日历 · 日历态"),
        ("03_market_main.png", "03 行情 · 上证指数红涨"),
        ("03_market_qcom.png", "03B 行情 · QCOM美股红跌"),
        ("03_market_keypad_v2.png", "03C 行情 · 极简代码键盘"),
        ("04_voice_v2_idle.png", "04 笑虾虾语音 · IDLE 待机"),
        ("04_voice_v2_listening.png", "04B 笑虾虾语音 · 我在听"),
        ("04_voice_v2_thinking.png", "04C 笑虾虾语音 · 想一想"),
        ("04_voice_v2_speaking.png", "04D 笑虾虾语音 · 播报摘要"),
        ("05_settings.png", "05 独立上滑 · 系统设置"),
    ]
    cols = 4
    rows = 3
    gx_pad = 32
    gy_pad = 92
    cell_gap_x = 28
    cell_gap_y = 48
    board_w = gx_pad * 2 + cols * 480 + (cols - 1) * cell_gap_x
    board_h = gy_pad + rows * 480 + (rows - 1) * cell_gap_y + 36
    board = Image.new("RGB", (board_w, board_h), (7, 13, 20))
    bdraw = ImageDraw.Draw(board)
    bdraw.text(
        (gx_pad, 24),
        "ANYUE Pixel Buddy · 全套 12 张 1:1 480×480 AMOLED 界面总览",
        fill=(248, 250, 252),
        font=title_font,
    )
    for idx, (fname, caption) in enumerate(grid_items):
        r = idx // cols
        c = idx % cols
        x = gx_pad + c * (480 + cell_gap_x)
        y = gy_pad + r * (480 + cell_gap_y)
        bdraw.text((x, y - 30), caption, fill=(203, 213, 225), font=label_font)
        bdraw.rectangle([x - 2, y - 2, x + 481, y + 481], outline=(54, 83, 116), width=2)
        tile = Image.open(SCREENS_DIR / fname).convert("RGB")
        board.paste(tile, (x, y))
    board.save(PREVIEWS_DIR / "showcase_complete_ui.png")


def audit_outputs(screens: dict[str, tuple[str, int, int, Path]]) -> None:
    # 1. Verify zero CSS font-size < 20px across all 480x480 screen HTMLs
    for key, (html, w, h, out_png) in screens.items():
        matches = [float(m) for m in re.findall(r"font-size:\s*(\d+(?:\.\d+)?)px", html)]
        if not matches:
            raise AssertionError(f"No CSS font-size rules found in {key}")
        min_px = min(matches)
        if min_px < 20.0:
            raise AssertionError(f"{key} violates >=20px font rule: min={min_px}px")
        if not out_png.is_file():
            raise AssertionError(f"Missing rendered PNG: {out_png}")
        with Image.open(out_png) as im:
            if im.size != (w, h):
                raise AssertionError(f"{out_png} size {im.size} != expected {(w, h)}")
        print(f"[PASS] {out_png.relative_to(REPO_ROOT)}  size={w}x{h}  min_font={min_px:g}px  bytes={out_png.stat().st_size}")

    for extra in [
        DIAGRAMS_DIR / "interaction_flow.png",
        PREVIEWS_DIR / "showcase_main_4_modules.png",
        PREVIEWS_DIR / "showcase_complete_ui.png",
    ]:
        if not extra.is_file():
            raise AssertionError(f"Missing output: {extra}")
        with Image.open(extra) as im:
            print(f"[PASS] {extra.relative_to(REPO_ROOT)}  size={im.size[0]}x{im.size[1]}  bytes={extra.stat().st_size}")


def main() -> int:
    for d in (SOURCE_DIR, SCREENS_DIR, DIAGRAMS_DIR, PREVIEWS_DIR):
        d.mkdir(parents=True, exist_ok=True)

    happy_uri = load_happy_data_uri()
    screens = build_screens(happy_uri)

    jobs: list[tuple[Path, Path, int, int]] = []
    for key, (html, w, h, out_png) in screens.items():
        src_html = SOURCE_DIR / f"{key}.html"
        src_html.write_text(html, encoding="utf-8")
        jobs.append((src_html, out_png, w, h))

    flow_svg_path = DIAGRAMS_DIR / "interaction_flow.svg"
    flow_svg_path.write_text(build_interaction_flow_svg(), encoding="utf-8")
    flow_png_path = DIAGRAMS_DIR / "interaction_flow.png"
    jobs.append((flow_svg_path, flow_png_path, 1600, 1080))

    with ThreadPoolExecutor(max_workers=4) as pool:
        futs = [pool.submit(render_with_chrome, inp, out, w, h) for inp, out, w, h in jobs]
        for fut in as_completed(futs):
            fut.result()

    compose_boards()
    audit_outputs(screens)
    return 0


if __name__ == "__main__":
    sys.exit(main())
