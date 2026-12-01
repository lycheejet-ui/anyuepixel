#!/usr/bin/env python3
"""Render all Weather & Calendar dual-mode 480x480 AMOLED mockups,
7 weather theme gallery, tap-transition storyboard, dark OLED desk preview,
and 1:1 typography/color verification sheet.

Usage:
  python3 assets/ui_redesign/weather_calendar/tools/render_weather_calendar.py
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, as_completed
import datetime
from pathlib import Path
import re
import shutil
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path("/Users/JethroLai/agy-test/anyuepixel")
REDESIGN_ROOT = REPO_ROOT / "assets" / "ui_redesign"
WC_ROOT = REDESIGN_ROOT / "weather_calendar"
SOURCE_DIR = WC_ROOT / "source"
SCREENS_DIR = WC_ROOT / "screens"
PREVIEWS_DIR = WC_ROOT / "previews"
TOP_SCREENS_DIR = REDESIGN_ROOT / "screens"

CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

# 1900-2100 deterministic Chinese lunar calendar bitmask table (standard HKO dataset)
LUNAR_INFO = [
    0x04BD8, 0x04AE0, 0x0A570, 0x054D5, 0x0D260, 0x0D950, 0x16554, 0x056A0, 0x09AD0, 0x055D2,
    0x04AE0, 0x0A5B6, 0x0A4D0, 0x0D250, 0x1D255, 0x0B540, 0x0D6A0, 0x0ADA2, 0x095B0, 0x14977,
    0x04970, 0x0A4B0, 0x0B4B5, 0x06A50, 0x06D40, 0x1AB54, 0x02B60, 0x09570, 0x052F2, 0x04970,
    0x06566, 0x0D4A0, 0x0EA50, 0x06E95, 0x05AD0, 0x02B60, 0x186E3, 0x092E0, 0x1C8D7, 0x0C950,
    0x0D4A0, 0x1D8A6, 0x0B550, 0x056A0, 0x1A5B4, 0x025D0, 0x092D0, 0x0D2B2, 0x0A950, 0x0B557,
    0x06CA0, 0x0B550, 0x15355, 0x04DA0, 0x0A5B0, 0x14573, 0x052B0, 0x0A9A8, 0x0E950, 0x06AA0,
    0x0AEA6, 0x0AB50, 0x04B60, 0x0AAE4, 0x0A570, 0x05260, 0x0F263, 0x0D950, 0x05B57, 0x056A0,
    0x096D0, 0x04DD5, 0x04AD0, 0x0A4D0, 0x0D4D4, 0x0D250, 0x0D558, 0x0B540, 0x0B6A0, 0x195A6,
    0x095B0, 0x049B0, 0x0A974, 0x0A4B0, 0x0B27A, 0x06A50, 0x06D40, 0x0AF46, 0x0AB60, 0x09570,
    0x04AF5, 0x04970, 0x064B0, 0x074A3, 0x0EA50, 0x06B58, 0x055C0, 0x0AB60, 0x096D5, 0x092E0,
    0x0C960, 0x0D954, 0x0D4A0, 0x0DA50, 0x07552, 0x056A0, 0x0ABB7, 0x025D0, 0x092D0, 0x0CAB5,
    0x0A950, 0x0B4A0, 0x0BAA4, 0x0AD50, 0x055D9, 0x04BA0, 0x0A5B0, 0x15176, 0x052B0, 0x0A930,
    0x07954, 0x06AA0, 0x0AD50, 0x05B52, 0x04B60, 0x0A6E6, 0x0A4E0, 0x0D260, 0x0EA65, 0x0D530,
    0x05AA0, 0x076A3, 0x096D0, 0x04AFB, 0x04AD0, 0x0A4D0, 0x1D0B6, 0x0D250, 0x0D520, 0x0DD45,
    0x0B5A0, 0x056D0, 0x055B2, 0x049B0, 0x0A577, 0x0A4B0, 0x0AA50, 0x1B255, 0x06D20, 0x0ADA0,
    0x14B63, 0x09370, 0x049F8, 0x04970, 0x064B0, 0x168A6, 0x0EA50, 0x06B20, 0x1A6C4, 0x0AAE0,
    0x0A2E0, 0x0D2E3, 0x0C960, 0x0D557, 0x0D4A0, 0x0DA50, 0x05D55, 0x056A0, 0x0A6D0, 0x055D4,
    0x052D0, 0x0A9B8, 0x0A950, 0x0B4A0, 0x0B6A6, 0x0AD50, 0x055A0, 0x0ABA4, 0x0A5B0, 0x052B0,
    0x0B273, 0x06930, 0x07337, 0x06AA0, 0x0AD50, 0x14B55, 0x04B60, 0x0A570, 0x054E4, 0x0D160,
    0x0E968, 0x0D520, 0x0DAA0, 0x16AA6, 0x056D0, 0x04AE0, 0x0A9D4, 0x0A2D0, 0x0D150, 0x0F252,
    0x0D520,
]

LUNAR_MONTHS = ["正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"]
LUNAR_DAYS_PREFIX = ["初", "十", "廿", "三"]
LUNAR_DIGITS = ["日", "一", "二", "三", "四", "五", "六", "七", "八", "九", "十"]
WEEKDAYS_ZH = ["星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日"]


def _leap_month(y: int) -> int:
    return LUNAR_INFO[y - 1900] & 0xF


def _leap_days(y: int) -> int:
    if _leap_month(y):
        return 30 if (LUNAR_INFO[y - 1900] & 0x10000) else 29
    return 0


def _month_days(y: int, m: int) -> int:
    return 30 if (LUNAR_INFO[y - 1900] & (0x10000 >> m)) else 29


def _year_days(y: int) -> int:
    s = 348
    info = LUNAR_INFO[y - 1900]
    i = 0x8000
    while i > 0x8:
        if info & i:
            s += 1
        i >>= 1
    return s + _leap_days(y)


def solar_to_lunar(d: datetime.date) -> tuple[int, int, int, bool]:
    base = datetime.date(1900, 1, 31)
    offset = (d - base).days
    year = 1900
    while year < 2101 and offset > 0:
        yd = _year_days(year)
        if offset < yd:
            break
        offset -= yd
        year += 1

    leap = _leap_month(year)
    is_leap = False
    month = 1
    while month <= 12 and offset > 0:
        if leap > 0 and month == leap + 1 and not is_leap:
            month -= 1
            is_leap = True
            md = _leap_days(year)
        else:
            md = _month_days(year, month)
        if offset < md:
            break
        offset -= md
        if is_leap and month == leap:
            is_leap = False
        month += 1
    return year, month, offset + 1, is_leap


def format_lunar_zh(d: datetime.date) -> str:
    _, month, day, is_leap = solar_to_lunar(d)
    m_str = ("闰" if is_leap else "") + LUNAR_MONTHS[month - 1] + "月"
    if day == 10:
        d_str = "初十"
    elif day == 20:
        d_str = "二十"
    elif day == 30:
        d_str = "三十"
    else:
        d_str = LUNAR_DAYS_PREFIX[day // 10] + LUNAR_DIGITS[day % 10]
    return f"农历{m_str}{d_str}"


def verify_lunar_table() -> None:
    assert solar_to_lunar(datetime.date(2024, 2, 10))[:3] == (2024, 1, 1, False)[:3]
    assert solar_to_lunar(datetime.date(2025, 1, 29))[:3] == (2025, 1, 1, False)[:3]
    assert solar_to_lunar(datetime.date(2026, 2, 17))[:3] == (2026, 1, 1, False)[:3]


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
    font-family: 'PingFang SC', 'SF Pro Display', 'Noto Sans SC', 'Hiragino Sans GB', sans-serif;
    font-variant-numeric: tabular-nums;
    position: relative;
  }
  .widget-card {
    position: absolute;
    inset: 8px;
    border-radius: 46px;
    overflow: hidden;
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
    background: rgba(255, 255, 255, 0.30);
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
    background: rgba(255, 255, 255, 0.24);
    z-index: 30;
  }
"""


def dots_html(active_idx: int = 1) -> str:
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


LOC_ARROW_SVG = """
<svg width="20" height="20" viewBox="0 0 24 24" fill="none" style="flex-shrink:0;">
  <path d="M20.5 3.5L3.5 10.8L10.8 13.2L13.2 20.5L20.5 3.5Z" fill="#FFFFFF" fill-opacity="0.95"/>
</svg>
"""


WEATHER_ICONS: dict[str, str] = {
    "sunny": """
    <svg width="54" height="54" viewBox="0 0 56 56" fill="none">
      <defs>
        <radialGradient id="sunG" cx="40%" cy="35%" r="60%">
          <stop offset="0%" stop-color="#FFF4B8"/>
          <stop offset="55%" stop-color="#FFD147"/>
          <stop offset="100%" stop-color="#F59E0B"/>
        </radialGradient>
      </defs>
      <circle cx="28" cy="28" r="14.5" fill="url(#sunG)"/>
      <path d="M28 5V10M28 46V51M5 28H10M46 28H51M11.7 11.7L15.3 15.3M40.7 40.7L44.3 44.3M44.3 11.7L40.7 15.3M15.3 40.7L11.7 44.3" stroke="#FFE17D" stroke-width="3.2" stroke-linecap="round"/>
    </svg>
    """,
    "cloudy": """
    <svg width="58" height="54" viewBox="0 0 60 56" fill="none">
      <defs>
        <linearGradient id="cG" x1="12" y1="18" x2="50" y2="48" gradientUnits="userSpaceOnUse">
          <stop offset="0%" stop-color="#FFFFFF"/>
          <stop offset="100%" stop-color="#D7E6F5"/>
        </linearGradient>
      </defs>
      <circle cx="40" cy="19" r="10.5" fill="#FFD35C"/>
      <path d="M18 44H44.5C50.299 44 55 39.299 55 33.5C55 28.051 50.851 23.573 45.543 23.051C43.761 16.685 37.916 12 31 12C22.716 12 16 18.716 16 27C16 27.619 16.038 28.229 16.111 28.828C11.494 29.749 8 33.82 8 38.7C8 41.9 12.1 44 18 44Z" fill="url(#cG)"/>
    </svg>
    """,
    "overcast": """
    <svg width="58" height="54" viewBox="0 0 60 56" fill="none">
      <path d="M25 32H47.5C51.642 32 55 28.642 55 24.5C55 20.62 52.049 17.43 48.27 17.04C46.97 12.4 42.73 9 37.7 9C31.68 9 26.8 13.88 26.8 19.9C26.8 20.32 26.82 20.73 26.87 21.14C23.56 21.79 21.05 24.69 21.05 28.18C21.05 30.5 22.8 32 25 32Z" fill="#B8C9D8"/>
      <path d="M15 44H41.5C46.747 44 51 39.747 51 34.5C51 29.591 47.272 25.55 42.49 25.056C40.822 19.257 35.483 15 29.15 15C21.556 15 15.4 21.156 15.4 28.75C15.4 29.315 15.434 29.872 15.5 30.42C11.24 31.264 8 35.025 8 39.55C8 42.3 10.9 44 15 44Z" fill="#ECF2F7"/>
    </svg>
    """,
    "rainy": """
    <svg width="58" height="54" viewBox="0 0 60 56" fill="none">
      <path d="M15 36H44C48.971 36 53 31.971 53 27C53 22.345 49.461 18.515 44.922 18.049C43.368 12.264 38.086 8 31.8 8C24.344 8 18.3 14.044 18.3 21.5C18.3 22.025 18.33 22.543 18.388 23.052C14.189 23.822 11 27.498 11 31.9C11 34.4 12.7 36 15 36Z" fill="#DDE9F4"/>
      <path d="M21 41L18.5 48M31 41L28.5 48M41 41L38.5 48" stroke="#6CE5E8" stroke-width="3.2" stroke-linecap="round"/>
    </svg>
    """,
    "thunder": """
    <svg width="58" height="54" viewBox="0 0 60 56" fill="none">
      <path d="M15 35H44C48.971 35 53 30.971 53 26C53 21.345 49.461 17.515 44.922 17.049C43.368 11.264 38.086 7 31.8 7C24.344 7 18.3 13.044 18.3 20.5C18.3 21.025 18.33 21.543 18.388 22.052C14.189 22.822 11 26.498 11 30.9C11 33.4 12.7 35 15 35Z" fill="#CED8EE"/>
      <path d="M32 32L24.5 42.5H31L28 52L38 40H31.5L32 32Z" fill="#FFD54F"/>
    </svg>
    """,
    "snowy": """
    <svg width="58" height="54" viewBox="0 0 60 56" fill="none">
      <path d="M15 35H44C48.971 35 53 30.971 53 26C53 21.345 49.461 17.515 44.922 17.049C43.368 11.264 38.086 7 31.8 7C24.344 7 18.3 13.044 18.3 20.5C18.3 21.025 18.33 21.543 18.388 22.052C14.189 22.822 11 26.498 11 30.9C11 33.4 12.7 35 15 35Z" fill="#F0F7FC"/>
      <circle cx="21" cy="43" r="2.6" fill="#FFFFFF"/>
      <circle cx="31" cy="47" r="2.6" fill="#DFF3FF"/>
      <circle cx="41" cy="43" r="2.6" fill="#FFFFFF"/>
    </svg>
    """,
    "night": """
    <svg width="54" height="54" viewBox="0 0 56 56" fill="none">
      <path d="M38.5 34.8C30.8 34.8 24.5 28.5 24.5 20.8C24.5 16.6 26.4 12.8 29.4 10.3C28.3 10.1 27.2 10 26 10C17.2 10 10 17.2 10 26C10 34.8 17.2 42 26 42C32.9 42 38.7 37.6 40.9 31.4C40.1 33.5 39.4 34.8 38.5 34.8Z" fill="#FFF1B8"/>
      <path d="M41 13L42.2 16.3L45.5 17.5L42.2 18.7L41 22L39.8 18.7L36.5 17.5L39.8 16.3L41 13Z" fill="#FFE699"/>
      <circle cx="46" cy="28" r="1.8" fill="#C7D2FE"/>
    </svg>
    """,
}

# Theme definitions: (key, label, city, temp, cond, hi, lo, grad_css, ambient_svg, swatch_hexes, cached)
WEATHER_THEMES = [
    (
        "weather_sunny",
        "晴天 · 清透天蓝/暖阳金",
        "广州市天河区",
        "28°",
        "晴",
        "30°",
        "21°",
        "linear-gradient(142deg, #1E74CF 0%, #3E9CE6 54%, #E7A854 100%)",
        """
        <div style="position:absolute;top:-70px;right:-70px;width:290px;height:290px;border-radius:999px;background:radial-gradient(circle, rgba(255,224,130,0.46) 0%, rgba(255,193,77,0.12) 48%, transparent 72%);pointer-events:none;"></div>
        """,
        ["#1E74CF", "#3E9CE6", "#E7A854"],
        False,
    ),
    (
        "weather_cloudy",
        "多云 · 雾霾蓝/银白（主视觉）",
        "广州市天河区",
        "20°",
        "多云",
        "26°",
        "19°",
        "linear-gradient(148deg, #33587A 0%, #567B9C 52%, #8BA6BF 100%)",
        """
        <div style="position:absolute;top:-40px;right:-60px;width:280px;height:280px;border-radius:999px;background:radial-gradient(circle, rgba(255,255,255,0.22) 0%, rgba(215,230,245,0.06) 55%, transparent 74%);pointer-events:none;"></div>
        <div style="position:absolute;bottom:-60px;right:-20px;width:260px;height:200px;border-radius:999px;background:radial-gradient(circle, rgba(245,212,158,0.14) 0%, transparent 70%);pointer-events:none;"></div>
        """,
        ["#33587A", "#567B9C", "#8BA6BF"],
        False,
    ),
    (
        "weather_overcast",
        "阴天 · 蓝灰/石板青",
        "广州市天河区",
        "22°",
        "阴",
        "24°",
        "18°",
        "linear-gradient(150deg, #2B3D4B 0%, #435969 54%, #5E7886 100%)",
        """
        <div style="position:absolute;top:20px;right:-50px;width:250px;height:220px;border-radius:999px;background:radial-gradient(circle, rgba(160,196,212,0.18) 0%, transparent 70%);pointer-events:none;"></div>
        """,
        ["#2B3D4B", "#435969", "#5E7886"],
        False,
    ),
    (
        "weather_rainy",
        "雨天 · 深海蓝/蓝绿冷灰",
        "广州市天河区",
        "18°",
        "中雨",
        "21°",
        "16°",
        "linear-gradient(152deg, #0F2B46 0%, #184D6B 54%, #2C6F7F 100%)",
        """
        <svg width="464" height="464" viewBox="0 0 464 464" fill="none" style="position:absolute;inset:0;pointer-events:none;opacity:0.22;">
          <line x1="330" y1="30" x2="296" y2="120" stroke="#99F6E4" stroke-width="2" stroke-linecap="round"/>
          <line x1="390" y1="70" x2="350" y2="180" stroke="#BAE6FD" stroke-width="2" stroke-linecap="round"/>
          <line x1="420" y1="190" x2="388" y2="278" stroke="#99F6E4" stroke-width="2" stroke-linecap="round"/>
          <line x1="340" y1="250" x2="306" y2="342" stroke="#BAE6FD" stroke-width="1.8" stroke-linecap="round"/>
        </svg>
        """,
        ["#0F2B46", "#184D6B", "#2C6F7F"],
        False,
    ),
    (
        "weather_thunder",
        "雷雨 · 深蓝紫/闪电暖芒",
        "广州市天河区",
        "23°",
        "雷阵雨",
        "26°",
        "20°",
        "linear-gradient(150deg, #1B1E42 0%, #2F3868 54%, #4B5680 100%)",
        """
        <div style="position:absolute;top:-30px;right:-30px;width:240px;height:240px;border-radius:999px;background:radial-gradient(circle, rgba(255,213,79,0.22) 0%, rgba(165,180,252,0.12) 48%, transparent 72%);pointer-events:none;"></div>
        """,
        ["#1B1E42", "#2F3868", "#FFD54F"],
        False,
    ),
    (
        "weather_snowy",
        "雪天 · 冰川蓝/银白淡青",
        "北京 · 示例",
        "1°",
        "小雪",
        "3°",
        "-4°",
        "linear-gradient(148deg, #274D6E 0%, #44779C 56%, #74A4C4 100%)",
        """
        <div style="position:absolute;top:52px;right:54px;width:16px;height:16px;border-radius:999px;background:rgba(255,255,255,0.24);"></div>
        <div style="position:absolute;top:138px;right:92px;width:10px;height:10px;border-radius:999px;background:rgba(255,255,255,0.32);"></div>
        <div style="position:absolute;top:210px;right:48px;width:14px;height:14px;border-radius:999px;background:rgba(224,242,254,0.26);"></div>
        <div style="position:absolute;bottom:108px;right:84px;width:12px;height:12px;border-radius:999px;background:rgba(255,255,255,0.22);"></div>
        """,
        ["#274D6E", "#44779C", "#74A4C4"],
        False,
    ),
    (
        "weather_night",
        "夜间 · 深靛蓝/午夜紫",
        "广州市天河区",
        "19°",
        "晴夜",
        "26°",
        "19°",
        "linear-gradient(150deg, #0D1538 0%, #1B275C 52%, #3B2D66 100%)",
        """
        <div style="position:absolute;top:64px;right:68px;width:4px;height:4px;border-radius:999px;background:rgba(255,255,255,0.65);"></div>
        <div style="position:absolute;top:118px;right:126px;width:3px;height:3px;border-radius:999px;background:rgba(255,255,255,0.45);"></div>
        <div style="position:absolute;top:164px;right:52px;width:5px;height:5px;border-radius:999px;background:rgba(254,243,199,0.55);"></div>
        <div style="position:absolute;top:-40px;right:-40px;width:240px;height:240px;border-radius:999px;background:radial-gradient(circle, rgba(167,139,250,0.20) 0%, transparent 70%);pointer-events:none;"></div>
        """,
        ["#0D1538", "#1B275C", "#3B2D66"],
        False,
    ),
    (
        "weather_cached",
        "离线缓存 · 简洁徽标区分",
        "广州市天河区",
        "20°",
        "多云",
        "26°",
        "19°",
        "linear-gradient(148deg, #33587A 0%, #567B9C 52%, #8BA6BF 100%)",
        """
        <div style="position:absolute;top:-40px;right:-60px;width:280px;height:280px;border-radius:999px;background:radial-gradient(circle, rgba(255,255,255,0.18) 0%, transparent 72%);pointer-events:none;"></div>
        """,
        ["#33587A", "#567B9C", "#FBBF24"],
        True,
    ),
]


def build_weather_html(
    key: str,
    city: str,
    temp: str,
    cond: str,
    hi: str,
    lo: str,
    grad_css: str,
    ambient_html: str,
    cached: bool,
) -> str:
    icon_key = key.replace("weather_", "")
    if icon_key == "cached":
        icon_key = "cloudy"
    icon_svg = WEATHER_ICONS[icon_key]

    cache_pill = ""
    if cached:
        cache_pill = """
        <div class="cache-pill">
          <span class="cache-dot"></span>
          <span>缓存</span>
        </div>
        """

    return wrap_html(
        key,
        f"""
        .card-bg {{
          background: {grad_css};
          border: 1px solid rgba(255, 255, 255, 0.16);
          padding: 36px 38px 54px 38px;
          display: flex;
          flex-direction: column;
          justify-content: space-between;
        }}
        .top-row {{
          display: flex;
          align-items: center;
          justify-content: space-between;
          gap: 12px;
          position: relative;
          z-index: 10;
        }}
        .loc {{
          display: flex;
          align-items: center;
          gap: 8px;
          font-size: 28px;
          font-weight: 600;
          color: #FFFFFF;
          max-width: 310px;
          white-space: nowrap;
          overflow: hidden;
          text-overflow: ellipsis;
        }}
        .cache-pill {{
          height: 38px;
          padding: 0 14px;
          border-radius: 19px;
          background: rgba(11, 22, 32, 0.42);
          border: 1px solid rgba(251, 191, 36, 0.55);
          display: inline-flex;
          align-items: center;
          gap: 8px;
          font-size: 20px;
          font-weight: 600;
          color: #FDE68A;
          flex-shrink: 0;
        }}
        .cache-dot {{
          width: 8px;
          height: 8px;
          border-radius: 999px;
          background: #FBBF24;
        }}
        .temp {{
          margin-top: 2px;
          font-size: 96px;
          font-weight: 300;
          line-height: 1.02;
          letter-spacing: -2px;
          color: #FFFFFF;
          position: relative;
          z-index: 10;
        }}
        .bottom-group {{
          position: relative;
          z-index: 10;
          margin-top: auto;
        }}
        .icon-wrap {{
          width: 58px;
          height: 54px;
          display: flex;
          align-items: center;
        }}
        .cond {{
          margin-top: 6px;
          font-size: 28px;
          font-weight: 600;
          color: #FFFFFF;
        }}
        .minmax {{
          margin-top: 10px;
          display: flex;
          align-items: baseline;
          font-size: 26px;
          font-weight: 500;
          color: #FFFFFF;
        }}
        .mm-lbl {{
          color: rgba(255, 255, 255, 0.80);
          margin-right: 6px;
        }}
        .mm-val {{
          color: #FFFFFF;
          font-weight: 600;
        }}
        .mm-gap {{
          width: 24px;
          display: inline-block;
        }}
        """,
        f"""
        <div class="widget-card card-bg">
          {ambient_html}
          <div>
            <div class="top-row">
              <div class="loc"><span>{city}</span>{LOC_ARROW_SVG}</div>
              {cache_pill}
            </div>
            <div class="temp">{temp}</div>
          </div>
          <div class="bottom-group">
            <div class="icon-wrap">{icon_svg}</div>
            <div class="cond">{cond}</div>
            <div class="minmax">
              <span class="mm-lbl">最高</span><span class="mm-val">{hi}</span>
              <span class="mm-gap"></span>
              <span class="mm-lbl">最低</span><span class="mm-val">{lo}</span>
            </div>
          </div>
        </div>
        {dots_html(1)}
        """,
    )


def build_calendar_html(today: datetime.date, lunar_str: str, with_almanac: bool) -> str:
    weekday_str = WEEKDAYS_ZH[today.weekday()]
    date_str = f"{today.month}月{today.day}日"

    if with_almanac:
        almanac_block = """
          <div class="divider"></div>
          <div class="almanac">
            <div class="alm-row">
              <span class="badge-yi">宜</span>
              <span class="alm-txt-yi">祭祀 · 出行</span>
            </div>
            <div class="alm-row">
              <span class="badge-ji">忌</span>
              <span class="alm-txt-ji">动土 · 安葬</span>
            </div>
          </div>
        """
    else:
        almanac_block = """
          <div class="divider"></div>
          <div class="alm-unavailable">今日黄历暂未同步</div>
        """

    return wrap_html(
        "calendar_today" if with_almanac else "calendar_no_almanac",
        """
        .cal-bg {
          background: linear-gradient(155deg, #101E25 0%, #152B34 52%, #0D1920 100%);
          border: 1px solid rgba(226, 198, 141, 0.22);
          padding: 40px 38px 54px 38px;
          display: flex;
          flex-direction: column;
        }
        .champ-glow {
          position: absolute;
          top: -60px;
          right: -60px;
          width: 260px;
          height: 260px;
          border-radius: 999px;
          background: radial-gradient(circle, rgba(226, 198, 141, 0.11) 0%, transparent 70%);
          pointer-events: none;
        }
        .date-hero {
          position: relative;
          z-index: 10;
          font-size: 70px;
          font-weight: 500;
          line-height: 1.06;
          color: #FAF6EE;
          letter-spacing: -1px;
        }
        .weekday {
          position: relative;
          z-index: 10;
          margin-top: 14px;
          font-size: 32px;
          font-weight: 600;
          color: #E2C68D;
        }
        .lunar {
          position: relative;
          z-index: 10;
          margin-top: 12px;
          font-size: 28px;
          font-weight: 500;
          color: #D8D2C5;
        }
        .divider {
          position: relative;
          z-index: 10;
          margin: 30px 0 24px 0;
          height: 1px;
          background: linear-gradient(90deg, rgba(226, 198, 141, 0.42), rgba(226, 198, 141, 0.04));
        }
        .almanac {
          position: relative;
          z-index: 10;
          display: flex;
          flex-direction: column;
          gap: 16px;
        }
        .alm-row {
          display: flex;
          align-items: center;
          gap: 14px;
        }
        .badge-yi, .badge-ji {
          width: 40px;
          height: 36px;
          border-radius: 10px;
          display: inline-flex;
          align-items: center;
          justify-content: center;
          font-size: 23px;
          font-weight: 700;
          flex-shrink: 0;
        }
        .badge-yi {
          background: rgba(126, 200, 169, 0.16);
          border: 1px solid rgba(126, 200, 169, 0.48);
          color: #8AD4B5;
        }
        .badge-ji {
          background: rgba(217, 120, 108, 0.16);
          border: 1px solid rgba(217, 120, 108, 0.48);
          color: #E0877B;
        }
        .alm-txt-yi {
          font-size: 25px;
          font-weight: 500;
          color: #E6ECE8;
        }
        .alm-txt-ji {
          font-size: 25px;
          font-weight: 500;
          color: #DFD6D1;
        }
        .alm-unavailable {
          position: relative;
          z-index: 10;
          margin-top: 8px;
          font-size: 22px;
          font-weight: 500;
          color: rgba(216, 210, 197, 0.56);
        }
        """,
        f"""
        <div class="widget-card cal-bg">
          <div class="champ-glow"></div>
          <div class="date-hero">{date_str}</div>
          <div class="weekday">{weekday_str}</div>
          <div class="lunar">{lunar_str}</div>
          {almanac_block}
        </div>
        {dots_html(1)}
        """,
    )


def build_typography_audit_html(lunar_str: str) -> str:
    return wrap_html(
        "typography_weather_calendar_480",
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
        .hdr-t { font-size: 22px; font-weight: 700; color: #7CFFD6; }
        .hdr-b { font-size: 20px; font-weight: 600; color: #E2C68D; }
        .row { display: flex; align-items: baseline; gap: 12px; }
        .sz { min-width: 58px; font-size: 20px; font-weight: 600; color: #94A3B8; }
        .w96 { font-size: 92px; font-weight: 300; line-height: 0.92; color: #FFFFFF; }
        .c68 { font-size: 64px; font-weight: 500; line-height: 1.02; color: #FAF6EE; }
        .c32 { font-size: 32px; font-weight: 600; line-height: 1.15; color: #E2C68D; }
        .w28 { font-size: 28px; font-weight: 600; line-height: 1.2; color: #FFFFFF; }
        .w26 { font-size: 26px; font-weight: 500; line-height: 1.2; color: rgba(255,255,255,0.88); }
        .c24yi { font-size: 24px; font-weight: 600; line-height: 1.2; color: #8AD4B5; }
        .c24ji { font-size: 24px; font-weight: 600; line-height: 1.2; color: #E0877B; }
        """,
        f"""
        <div class="wrap">
          <div class="hdr">
            <span class="hdr-t">天气与日历 1:1 字体规范</span>
            <span class="hdr-b">≥22px</span>
          </div>
          <div class="row"><span class="sz">92px</span><span class="w96">20°</span></div>
          <div class="row"><span class="sz">64px</span><span class="c68">12月1日</span></div>
          <div class="row"><span class="sz">32px</span><span class="c32">星期二 · 香槟金</span></div>
          <div class="row"><span class="sz">28px</span><span class="w28">广州市天河区  多云  {lunar_str}</span></div>
          <div class="row"><span class="sz">26px</span><span class="w26">最高 26°   最低 19°</span></div>
          <div class="row"><span class="sz">24px</span><span class="c24yi">宜 祭祀 · 出行</span>&nbsp;&nbsp;<span class="c24ji">忌 动土 · 安葬</span></div>
        </div>
        """,
    )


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


def hex_to_rgb(h: str) -> tuple[int, int, int]:
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def compose_previews() -> None:
    title_font = pick_font(30)
    label_font = pick_font(22)
    small_font = pick_font(19)

    # 1. Weather Themes Gallery (4x2 at exact 1:1 480x480 + palette swatches)
    cols, rows = 4, 2
    gx, gy = 32, 92
    gap_x, gap_y = 28, 76
    w = gx * 2 + cols * 480 + (cols - 1) * gap_x
    h = gy + rows * 480 + (rows - 1) * gap_y + 72
    gallery = Image.new("RGB", (w, h), (7, 13, 20))
    draw = ImageDraw.Draw(gallery)
    draw.text(
        (gx, 22),
        "Weather 模块 · 七种天气动态渐变配色与离线缓存态（1:1 480×480）",
        fill=(248, 250, 252),
        font=title_font,
    )
    for idx, theme in enumerate(WEATHER_THEMES):
        key, label, _, _, _, _, _, _, _, swatches, _ = theme
        r, c = divmod(idx, cols)
        x = gx + c * (480 + gap_x)
        y = gy + r * (480 + gap_y)
        draw.text((x, y - 32), label, fill=(203, 213, 225), font=label_font)
        draw.rectangle([x - 2, y - 2, x + 481, y + 481], outline=(54, 83, 116), width=2)
        tile = Image.open(SCREENS_DIR / f"{key}.png").convert("RGB")
        gallery.paste(tile, (x, y))
        sx = x
        sy = y + 490
        for hx in swatches:
            draw.rounded_rectangle([sx, sy, sx + 26, sy + 22], radius=5, fill=hex_to_rgb(hx), outline=(148, 163, 184))
            draw.text((sx + 32, sy - 1), hx, fill=(148, 163, 184), font=small_font)
            sx += 130
    gallery.save(PREVIEWS_DIR / "weather_themes_gallery.png")

    # 2. Weather <-> Calendar Single-Tap Transition Storyboard (true 1:1 480x480 panels)
    w_img = Image.open(SCREENS_DIR / "weather_cloudy.png").convert("RGB")
    c_img = Image.open(SCREENS_DIR / "calendar_today.png").convert("RGB")
    mid_img = Image.blend(w_img, c_img, 0.5)

    steps = [
        (w_img, "默认进入 · Weather（天气态）", "显示当前温度 / 城市 / 天气 / 最高最低温"),
        (mid_img, "单击屏幕 · 180ms 淡入淡出中段", "无 Tab · 无多余按钮 · 轻触(<15px)触发"),
        (c_img, "切换完成 · Calendar（日历态）", "再次单击返回 Weather · 左/右滑仍切主模块"),
    ]
    tw = 32 * 2 + 480 * 3 + 68 * 2
    th = 112 + 480 + 82
    trans = Image.new("RGB", (tw, th), (7, 13, 20))
    td = ImageDraw.Draw(trans)
    td.text(
        (32, 22),
        "Weather & Calendar · 同屏单击切换效果示意（160–220 ms 轻量过渡）",
        fill=(248, 250, 252),
        font=title_font,
    )
    td.text(
        (32, 62),
        "左/右滑：切换四个主模块（|Δx|≥50px）   |   上滑：进入 Settings（Δy≤-60px）   |   单击：Weather ↔ Calendar",
        fill=(124, 255, 214),
        font=small_font,
    )
    for idx, (im, cap, sub) in enumerate(steps):
        x = 32 + idx * (480 + 68)
        y = 112
        td.text((x, y - 28), cap, fill=(248, 250, 252), font=label_font)
        td.rectangle([x - 2, y - 2, x + 481, y + 481], outline=(54, 83, 116), width=2)
        trans.paste(im, (x, y))
        td.text((x, y + 492), sub, fill=(148, 163, 184), font=small_font)
        if idx < 2:
            ax = x + 480 + 12
            ay = y + 240
            td.line([ax, ay, ax + 34, ay], fill=(237, 0, 6), width=4)
            td.polygon([(ax + 34, ay - 8), (ax + 46, ay), (ax + 34, ay + 8)], fill=(237, 0, 6))
    trans.save(PREVIEWS_DIR / "weather_calendar_transition.png")

    # 3. Deep Dark OLED Physical Hardware Bezel Preview (1:1 480x480 screen pixels inside 2.16" frame)
    bw, bh = 1220, 720
    dev = Image.new("RGB", (bw, bh), (6, 9, 14))
    dd = ImageDraw.Draw(dev)
    dd.text(
        (48, 28),
        "2.16 英寸 AMOLED 深色真机模拟预览（画面保持 1:1 480×480 原生像素）",
        fill=(248, 250, 252),
        font=title_font,
    )
    dd.text(
        (48, 68),
        "左侧：默认进入 Weather（广州市天河区 · 多云 20°）      右侧：单击屏幕切换 Calendar（公历 + 农历 + 宜忌）",
        fill=(148, 163, 184),
        font=small_font,
    )
    for idx, (im, cap) in enumerate([(w_img, "Weather 天气界面"), (c_img, "Calendar 日历界面")]):
        bx = 54 + idx * 576
        by = 114
        # Outer anodized dark aluminum bezel
        dd.rounded_rectangle([bx, by, bx + 536, by + 536], radius=64, fill=(18, 21, 28), outline=(52, 58, 70), width=3)
        # Inner pure black OLED glass border
        dd.rounded_rectangle([bx + 14, by + 14, bx + 522, by + 522], radius=54, fill=(5, 7, 10))
        # Exact 1:1 480x480 active panel
        dev.paste(im, (bx + 28, by + 28))
        dd.text((bx + 178, by + 554), cap, fill=(226, 232, 240), font=label_font)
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
        PREVIEWS_DIR / "weather_themes_gallery.png",
        PREVIEWS_DIR / "weather_calendar_transition.png",
        PREVIEWS_DIR / "device_preview_dark_oled.png",
        TOP_SCREENS_DIR / "02_weather_main.png",
        TOP_SCREENS_DIR / "02_calendar_main.png",
    ):
        if not p.is_file():
            raise AssertionError(f"Missing {p}")
        with Image.open(p) as im:
            print(f"[PASS] {p.relative_to(REPO_ROOT)}  size={im.size[0]}x{im.size[1]}  bytes={p.stat().st_size}")


def main() -> int:
    verify_lunar_table()
    today = datetime.date(2026, 12, 1)
    lunar_str = format_lunar_zh(today)
    print(f"[INFO] Verified date: {today.isoformat()} {WEEKDAYS_ZH[today.weekday()]} {lunar_str}")

    for d in (SOURCE_DIR, SCREENS_DIR, PREVIEWS_DIR, TOP_SCREENS_DIR):
        d.mkdir(parents=True, exist_ok=True)

    screens: dict[str, tuple[str, Path]] = {}
    for key, _, city, temp, cond, hi, lo, grad_css, ambient_html, _, cached in WEATHER_THEMES:
        screens[key] = (
            build_weather_html(key, city, temp, cond, hi, lo, grad_css, ambient_html, cached),
            SCREENS_DIR / f"{key}.png",
        )

    screens["calendar_today"] = (
        build_calendar_html(today, lunar_str, with_almanac=True),
        SCREENS_DIR / "calendar_today.png",
    )
    screens["calendar_no_almanac"] = (
        build_calendar_html(today, lunar_str, with_almanac=False),
        SCREENS_DIR / "calendar_no_almanac.png",
    )
    screens["typography_weather_calendar_480"] = (
        build_typography_audit_html(lunar_str),
        PREVIEWS_DIR / "typography_weather_calendar_480.png",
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
    shutil.copy2(SCREENS_DIR / "weather_cloudy.png", TOP_SCREENS_DIR / "02_weather_main.png")
    shutil.copy2(SCREENS_DIR / "calendar_today.png", TOP_SCREENS_DIR / "02_calendar_main.png")
    audit_outputs(screens)
    return 0


if __name__ == "__main__":
    sys.exit(main())
