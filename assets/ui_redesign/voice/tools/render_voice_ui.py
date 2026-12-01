#!/usr/bin/env python3
"""Render all Voice Assistant UI (笑虾虾 — Voice-First, Mascot-Driven)
480x480 mockups, complete state transition diagram, 8-state gallery,
dark OLED desk preview, and 1:1 typography sheet.

Usage:
  python3 assets/ui_redesign/voice/tools/render_voice_ui.py
"""

from __future__ import annotations

import base64
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import re
import shutil
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path("/Users/JethroLai/agy-test/anyuepixel")
REDESIGN_ROOT = REPO_ROOT / "assets" / "ui_redesign"
VOICE_ROOT = REDESIGN_ROOT / "voice"
SOURCE_DIR = VOICE_ROOT / "source"
SCREENS_DIR = VOICE_ROOT / "screens"
DIAGRAMS_DIR = VOICE_ROOT / "diagrams"
PREVIEWS_DIR = VOICE_ROOT / "previews"
TOP_SCREENS_DIR = REDESIGN_ROOT / "screens"

MASCOT_DIR = REPO_ROOT / "assets" / "mascot" / "xiaoxiaxia"
CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"


def load_data_uri(rel_path: str) -> str:
    p = MASCOT_DIR / rel_path
    if not p.is_file():
        raise FileNotFoundError(f"Missing Xiao Xia Xia asset: {p}")
    b64 = base64.b64encode(p.read_bytes()).decode("ascii")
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
    color: #FAF7F0;
    font-family: 'PingFang SC', 'SF Pro Display', 'Noto Sans SC', 'Hiragino Sans GB', sans-serif;
    font-variant-numeric: tabular-nums;
    position: relative;
  }
  .widget-card {
    position: absolute;
    inset: 8px;
    border-radius: 46px;
    overflow: hidden;
    background: linear-gradient(155deg, #131E29 0%, #0E1721 56%, #0B121A 100%);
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


def dots_html(active_idx: int = 3) -> str:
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


MIC_LG_SVG = """
<svg width="34" height="34" viewBox="0 0 24 24" fill="none">
  <rect x="8.5" y="2.5" width="7" height="11.5" rx="3.5" fill="#FFFFFF"/>
  <path d="M5 11.5C5 15.366 8.13401 18.5 12 18.5C15.866 18.5 19 15.366 19 11.5" stroke="#FFFFFF" stroke-width="2.3" stroke-linecap="round"/>
  <path d="M12 18.5V21.5M8.5 21.5H15.5" stroke="#FFFFFF" stroke-width="2.3" stroke-linecap="round"/>
</svg>
"""

MIC_SM_SVG = """
<svg width="24" height="24" viewBox="0 0 24 24" fill="none" style="flex-shrink:0;">
  <rect x="9" y="3" width="6" height="10.5" rx="3" fill="#ED0006"/>
  <path d="M5.5 11.5C5.5 15.09 8.41 18 12 18C15.59 18 18.5 15.09 18.5 11.5" stroke="#FAF7F0" stroke-width="2.2" stroke-linecap="round"/>
  <path d="M12 18V21M9 21H15" stroke="#FAF7F0" stroke-width="2.2" stroke-linecap="round"/>
</svg>
"""

WAVE_SIDE_L = """
<svg width="44" height="44" viewBox="0 0 44 44" fill="none">
  <rect x="6" y="16" width="5" height="12" rx="2.5" fill="#6ED3C5" fill-opacity="0.45"/>
  <rect x="17" y="10" width="5" height="24" rx="2.5" fill="#6ED3C5" fill-opacity="0.72"/>
  <rect x="28" y="6" width="5" height="32" rx="2.5" fill="#6ED3C5" fill-opacity="0.95"/>
</svg>
"""

WAVE_SIDE_R = """
<svg width="44" height="44" viewBox="0 0 44 44" fill="none">
  <rect x="11" y="6" width="5" height="32" rx="2.5" fill="#6ED3C5" fill-opacity="0.95"/>
  <rect x="22" y="10" width="5" height="24" rx="2.5" fill="#6ED3C5" fill-opacity="0.72"/>
  <rect x="33" y="16" width="5" height="12" rx="2.5" fill="#6ED3C5" fill-opacity="0.45"/>
</svg>
"""

CHECK_SVG = """
<svg width="26" height="26" viewBox="0 0 24 24" fill="none" style="flex-shrink:0;">
  <circle cx="12" cy="12" r="10" fill="rgba(138, 212, 181, 0.22)" stroke="#8AD4B5" stroke-width="2"/>
  <path d="M8 12.2L10.8 15L16.2 9.4" stroke="#8AD4B5" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"/>
</svg>
"""

MUTE_SPEAKER_SVG = """
<svg width="22" height="22" viewBox="0 0 24 24" fill="none" style="flex-shrink:0;">
  <path d="M3.5 9.5V14.5H7.5L12.5 19V5L7.5 9.5H3.5Z" fill="#E6A94A"/>
  <path d="M16.5 9.5L21 14M21 9.5L16.5 14" stroke="#E6A94A" stroke-width="2.3" stroke-linecap="round"/>
</svg>
"""


def build_screens(uris: dict[str, str]) -> dict[str, tuple[str, Path]]:
    screens: dict[str, tuple[str, Path]] = {}

    # 1. IDLE
    screens["voice_idle"] = (
        wrap_html(
            "voice_idle",
            """
            .pad {
              padding: 26px 32px 54px 32px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .glow {
              position: absolute;
              top: 38px;
              left: 50%;
              transform: translateX(-50%);
              width: 270px;
              height: 270px;
              border-radius: 999px;
              background: radial-gradient(circle, rgba(251, 148, 118, 0.14) 0%, rgba(110, 211, 197, 0.05) 55%, transparent 75%);
            }
            .name-tag {
              font-size: 24px;
              font-weight: 600;
              color: #9BB0BC;
              letter-spacing: 1px;
              z-index: 5;
            }
            .mascot {
              width: 214px;
              height: 214px;
              object-fit: contain;
              z-index: 5;
            }
            .ptt-area {
              display: flex;
              flex-direction: column;
              align-items: center;
              gap: 10px;
              z-index: 10;
            }
            .mic-ring {
              width: 88px;
              height: 88px;
              border-radius: 999px;
              background: rgba(237, 0, 6, 0.16);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .mic-btn {
              width: 72px;
              height: 72px;
              border-radius: 999px;
              background: linear-gradient(145deg, #FF383F 0%, #ED0006 70%, #B80005 100%);
              display: flex;
              align-items: center;
              justify-content: center;
            }
            .prompt {
              font-size: 26px;
              font-weight: 600;
              color: #FAF7F0;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="glow"></div>
              <div class="name-tag">笑虾虾</div>
              <img class="mascot" src="{uris['front']}" alt="笑虾虾" />
              <div class="ptt-area">
                <div class="mic-ring"><div class="mic-btn">{MIC_LG_SVG}</div></div>
                <div class="prompt">按住说话</div>
              </div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_idle.png",
    )

    # 2. LISTENING (Zero speech-to-text!)
    screens["voice_listening"] = (
        wrap_html(
            "voice_listening",
            """
            .pad {
              padding: 28px 32px 54px 32px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .glow {
              position: absolute;
              top: 32px;
              left: 50%;
              transform: translateX(-50%);
              width: 300px;
              height: 300px;
              border-radius: 999px;
              background: radial-gradient(circle, rgba(110, 211, 197, 0.20) 0%, transparent 72%);
            }
            .stage {
              position: relative;
              width: 264px;
              height: 264px;
              display: flex;
              align-items: center;
              justify-content: center;
              margin-top: 8px;
              z-index: 5;
            }
            .ring-outer {
              position: absolute;
              inset: 0;
              border-radius: 999px;
              border: 2px solid rgba(110, 211, 197, 0.28);
            }
            .ring-inner {
              position: absolute;
              inset: 20px;
              border-radius: 999px;
              border: 2px solid rgba(110, 211, 197, 0.52);
              background: rgba(110, 211, 197, 0.06);
            }
            .p1, .p2, .p3 {
              position: absolute;
              border-radius: 999px;
              background: #6ED3C5;
            }
            .p1 { width: 8px; height: 8px; top: 18px; right: 32px; opacity: 0.75; }
            .p2 { width: 6px; height: 6px; bottom: 30px; left: 22px; opacity: 0.65; }
            .p3 { width: 7px; height: 7px; top: 64px; left: 10px; opacity: 0.55; }
            .mascot {
              width: 196px;
              height: 196px;
              object-fit: contain;
              position: relative;
              z-index: 6;
            }
            .status-box {
              display: flex;
              flex-direction: column;
              align-items: center;
              gap: 10px;
              z-index: 10;
            }
            .state-row {
              display: flex;
              align-items: center;
              gap: 10px;
              font-size: 30px;
              font-weight: 700;
              color: #6ED3C5;
            }
            .rec-dot {
              width: 12px;
              height: 12px;
              border-radius: 999px;
              background: #ED0006;
            }
            .hint {
              font-size: 24px;
              font-weight: 500;
              color: #9BB0BC;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="glow"></div>
              <div class="stage">
                <div class="ring-outer"></div>
                <div class="ring-inner"></div>
                <span class="p1"></span><span class="p2"></span><span class="p3"></span>
                <img class="mascot" src="{uris['3quarter']}" alt="笑虾虾聆听中" />
              </div>
              <div class="status-box">
                <div class="state-row"><span class="rec-dot"></span><span>我在听</span></div>
                <div class="hint">松开结束</div>
              </div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_listening.png",
    )

    # 3. THINKING (curious expression)
    screens["voice_thinking"] = (
        wrap_html(
            "voice_thinking",
            """
            .pad {
              padding: 34px 32px 58px 32px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .glow {
              position: absolute;
              top: 40px;
              left: 50%;
              transform: translateX(-50%);
              width: 260px;
              height: 260px;
              border-radius: 999px;
              background: radial-gradient(circle, rgba(110, 211, 197, 0.14) 0%, transparent 72%);
            }
            .mascot {
              margin-top: 12px;
              width: 232px;
              height: 232px;
              object-fit: contain;
              z-index: 5;
            }
            .think-foot {
              display: flex;
              flex-direction: column;
              align-items: center;
              gap: 16px;
              z-index: 10;
            }
            .tdots {
              display: flex;
              gap: 12px;
              align-items: center;
            }
            .td {
              width: 10px;
              height: 10px;
              border-radius: 999px;
              background: #6ED3C5;
            }
            .td1 { opacity: 0.35; }
            .td2 { opacity: 0.70; }
            .td3 { opacity: 1.00; }
            .state-txt {
              font-size: 30px;
              font-weight: 700;
              color: #FAF7F0;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="glow"></div>
              <img class="mascot" src="{uris['curious']}" alt="笑虾虾思考中" />
              <div class="think-foot">
                <div class="tdots"><span class="td td1"></span><span class="td td2"></span><span class="td td3"></span></div>
                <div class="state-txt">想一想…</div>
              </div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_thinking.png",
    )

    # 4A. SPEAKING (Primary answer + rhythmic soundwaves + 按住打断)
    screens["voice_speaking"] = (
        wrap_html(
            "voice_speaking",
            """
            .pad {
              padding: 24px 30px 52px 30px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .avatar-row {
              display: flex;
              align-items: center;
              justify-content: center;
              gap: 16px;
              z-index: 5;
            }
            .mascot-sm {
              width: 136px;
              height: 136px;
              object-fit: contain;
            }
            .answer-box {
              text-align: center;
              padding: 0 8px;
              z-index: 10;
            }
            .ans-hero {
              font-size: 36px;
              font-weight: 700;
              line-height: 1.25;
              color: #FAF7F0;
            }
            .ans-sub {
              margin-top: 10px;
              font-size: 28px;
              font-weight: 500;
              line-height: 1.38;
              color: #D4DFE5;
            }
            .barge-pill {
              height: 52px;
              padding: 0 26px;
              border-radius: 26px;
              background: rgba(237, 0, 6, 0.14);
              border: 1.5px solid rgba(237, 0, 6, 0.55);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 24px;
              font-weight: 600;
              color: #FAF7F0;
              z-index: 10;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="avatar-row">
                {WAVE_SIDE_L}
                <img class="mascot-sm" src="{uris['happy_01']}" alt="笑虾虾回答中" />
                {WAVE_SIDE_R}
              </div>
              <div class="answer-box">
                <div class="ans-hero">广州今天多云</div>
                <div class="ans-sub">20° ~ 26°，体感舒适</div>
              </div>
              <div class="barge-pill">{MIC_SM_SVG}<span>按住打断</span></div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_speaking.png",
    )

    # 4B. SPEAKING LONG (Complex Q&A -> 2–3 line core conclusion, no scroll, no shrinking)
    screens["voice_speaking_long"] = (
        wrap_html(
            "voice_speaking_long",
            """
            .pad {
              padding: 22px 28px 52px 28px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .avatar-row {
              display: flex;
              align-items: center;
              justify-content: center;
              gap: 14px;
              z-index: 5;
            }
            .mascot-sm {
              width: 118px;
              height: 118px;
              object-fit: contain;
            }
            .answer-box {
              text-align: center;
              padding: 0 6px;
              z-index: 10;
            }
            .ans-hero {
              font-size: 34px;
              font-weight: 700;
              line-height: 1.24;
              color: #FAF7F0;
            }
            .ans-sub {
              margin-top: 10px;
              font-size: 28px;
              font-weight: 500;
              line-height: 1.38;
              color: #D4DFE5;
            }
            .barge-pill {
              height: 52px;
              padding: 0 26px;
              border-radius: 26px;
              background: rgba(237, 0, 6, 0.14);
              border: 1.5px solid rgba(237, 0, 6, 0.55);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 24px;
              font-weight: 600;
              color: #FAF7F0;
              z-index: 10;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="avatar-row">
                {WAVE_SIDE_L}
                <img class="mascot-sm" src="{uris['happy_01']}" alt="笑虾虾回答摘要" />
                {WAVE_SIDE_R}
              </div>
              <div class="answer-box">
                <div class="ans-hero">建议先逛陈家祠</div>
                <div class="ans-sub">上午去西关喝早茶<br/>傍晚再到沙面散步</div>
              </div>
              <div class="barge-pill">{MIC_SM_SVG}<span>按住打断</span></div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_speaking_long.png",
    )

    # 5. SUCCESS
    screens["voice_success"] = (
        wrap_html(
            "voice_success",
            """
            .pad {
              padding: 24px 30px 52px 30px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .glow {
              position: absolute;
              top: 24px;
              left: 50%;
              transform: translateX(-50%);
              width: 240px;
              height: 240px;
              border-radius: 999px;
              background: radial-gradient(circle, rgba(138, 212, 181, 0.16) 0%, transparent 72%);
            }
            .mascot {
              width: 190px;
              height: 190px;
              object-fit: contain;
              z-index: 5;
            }
            .done-box {
              display: flex;
              flex-direction: column;
              align-items: center;
              gap: 8px;
              z-index: 10;
            }
            .done-title {
              display: flex;
              align-items: center;
              gap: 10px;
              font-size: 32px;
              font-weight: 700;
              color: #8AD4B5;
            }
            .done-sub {
              font-size: 28px;
              font-weight: 500;
              color: #FAF7F0;
            }
            .hint {
              font-size: 24px;
              font-weight: 500;
              color: #9BB0BC;
              z-index: 10;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="glow"></div>
              <img class="mascot" src="{uris['happy']}" alt="笑虾虾完成" />
              <div class="done-box">
                <div class="done-title">{CHECK_SVG}<span>提醒已设置</span></div>
                <div class="done-sub">明早 08:30 · 喝早茶</div>
              </div>
              <div class="hint">按住继续说</div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_success.png",
    )

    # 6A. ERROR - Network / Request Failed
    screens["voice_error_network"] = (
        wrap_html(
            "voice_error_network",
            """
            .pad {
              padding: 26px 30px 52px 30px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .glow {
              position: absolute;
              top: 30px;
              left: 50%;
              transform: translateX(-50%);
              width: 240px;
              height: 240px;
              border-radius: 999px;
              background: radial-gradient(circle, rgba(230, 169, 74, 0.14) 0%, transparent 72%);
            }
            .mascot {
              width: 186px;
              height: 186px;
              object-fit: contain;
              opacity: 0.88;
              z-index: 5;
            }
            .err-box {
              text-align: center;
              z-index: 10;
            }
            .err-title {
              font-size: 30px;
              font-weight: 700;
              color: #E6A94A;
            }
            .err-sub {
              margin-top: 8px;
              font-size: 26px;
              font-weight: 500;
              color: #D4DFE5;
            }
            .retry-pill {
              height: 54px;
              padding: 0 28px;
              border-radius: 27px;
              background: rgba(237, 0, 6, 0.15);
              border: 1.5px solid rgba(237, 0, 6, 0.60);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 24px;
              font-weight: 600;
              color: #FAF7F0;
              z-index: 10;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="glow"></div>
              <img class="mascot" src="{uris['front']}" alt="笑虾虾提示" />
              <div class="err-box">
                <div class="err-title">网络开小差了</div>
                <div class="err-sub">再试一次吧</div>
              </div>
              <div class="retry-pill">{MIC_SM_SVG}<span>按住重试</span></div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_error_network.png",
    )

    # 6B. ERROR - TTS Failed (Keep screen answer visible + brief voice error)
    screens["voice_error_tts"] = (
        wrap_html(
            "voice_error_tts",
            """
            .pad {
              padding: 24px 30px 52px 30px;
              display: flex;
              flex-direction: column;
              align-items: center;
              justify-content: space-between;
            }
            .top-cluster {
              display: flex;
              flex-direction: column;
              align-items: center;
              gap: 10px;
              z-index: 5;
            }
            .mascot-sm {
              width: 112px;
              height: 112px;
              object-fit: contain;
            }
            .tts-pill {
              height: 40px;
              padding: 0 18px;
              border-radius: 20px;
              background: rgba(230, 169, 74, 0.14);
              border: 1px solid rgba(230, 169, 74, 0.45);
              display: inline-flex;
              align-items: center;
              gap: 8px;
              font-size: 22px;
              font-weight: 600;
              color: #E6A94A;
            }
            .answer-box {
              text-align: center;
              z-index: 10;
            }
            .ans-hero {
              font-size: 34px;
              font-weight: 700;
              line-height: 1.25;
              color: #FAF7F0;
            }
            .ans-sub {
              margin-top: 8px;
              font-size: 28px;
              font-weight: 500;
              line-height: 1.35;
              color: #D4DFE5;
            }
            .retry-pill {
              height: 52px;
              padding: 0 26px;
              border-radius: 26px;
              background: rgba(237, 0, 6, 0.14);
              border: 1.5px solid rgba(237, 0, 6, 0.55);
              display: inline-flex;
              align-items: center;
              gap: 10px;
              font-size: 24px;
              font-weight: 600;
              color: #FAF7F0;
              z-index: 10;
            }
            """,
            f"""
            <div class="widget-card pad">
              <div class="top-cluster">
                <img class="mascot-sm" src="{uris['front']}" alt="笑虾虾" />
                <div class="tts-pill">{MUTE_SPEAKER_SVG}<span>语音播报不可用</span></div>
              </div>
              <div class="answer-box">
                <div class="ans-hero">明天多云 19°~26°</div>
                <div class="ans-sub">体感舒适，无需带伞</div>
              </div>
              <div class="retry-pill">{MIC_SM_SVG}<span>按住继续说</span></div>
            </div>
            {dots_html(3)}
            """,
        ),
        SCREENS_DIR / "voice_error_tts.png",
    )

    # Typography Audit Sheet (Exact 1:1 480x480)
    screens["typography_voice_480"] = (
        wrap_html(
            "typography_voice_480",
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
            .hdr-t { font-size: 22px; font-weight: 700; color: #6ED3C5; }
            .hdr-b { font-size: 20px; font-weight: 600; color: #E2C68D; }
            .row { display: flex; align-items: baseline; gap: 12px; }
            .sz { min-width: 60px; font-size: 20px; font-weight: 600; color: #9BB0BC; }
            .t36 { font-size: 36px; font-weight: 700; line-height: 1.15; color: #FAF7F0; }
            .t30 { font-size: 30px; font-weight: 700; line-height: 1.18; color: #6ED3C5; }
            .t28 { font-size: 28px; font-weight: 500; line-height: 1.25; color: #D4DFE5; }
            .t26 { font-size: 26px; font-weight: 600; line-height: 1.2; color: #FAF7F0; }
            .t24 { font-size: 24px; font-weight: 500; line-height: 1.2; color: #9BB0BC; }
            .t22 { font-size: 22px; font-weight: 600; line-height: 1.2; color: #E6A94A; }
            """,
            """
            <div class="wrap">
              <div class="hdr">
                <span class="hdr-t">笑虾虾语音 1:1 字体验收</span>
                <span class="hdr-b">≥22px</span>
              </div>
              <div class="row"><span class="sz">36px</span><span class="t36">广州今天多云（核心答案）</span></div>
              <div class="row"><span class="sz">30px</span><span class="t30">我在听 · 想一想…（状态）</span></div>
              <div class="row"><span class="sz">28px</span><span class="t28">20° ~ 26°，体感舒适（正文）</span></div>
              <div class="row"><span class="sz">26px</span><span class="t26">按住说话 · 再试一次吧</span></div>
              <div class="row"><span class="sz">24px</span><span class="t24">松开结束 · 按住打断（操作）</span></div>
              <div class="row"><span class="sz">22px</span><span class="t22">语音播报不可用 · 网络开小差了</span></div>
            </div>
            """,
        ),
        PREVIEWS_DIR / "typography_voice_480.png",
    )

    return screens


def build_state_machine_svg() -> str:
    return """<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="1040" viewBox="0 0 1600 1040">
  <defs>
    <marker id="arrWhite" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#FAF7F0"/>
    </marker>
    <marker id="arrTeal" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#6ED3C5"/>
    </marker>
    <marker id="arrRed" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#FF4D57"/>
    </marker>
    <marker id="arrAmber" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#E6A94A"/>
    </marker>
    <marker id="arrJade" markerWidth="12" markerHeight="12" refX="10" refY="6" orient="auto">
      <path d="M2,2 L10,6 L2,10 Z" fill="#8AD4B5"/>
    </marker>
  </defs>

  <rect width="1600" height="1040" fill="#0B1620"/>

  <!-- Header -->
  <text x="64" y="66" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="34" font-weight="700">笑虾虾语音助手 · Voice-First 完整状态转换与打断流程</text>
  <text x="64" y="104" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="500">无语音转录文字 · 无聊天气泡 · 按住说话 → 松开思考 → 播报答案（支持播报中随时按住打断重录）</text>

  <!-- 1. IDLE Box -->
  <rect x="64" y="190" width="280" height="220" rx="26" fill="#131E29" stroke="#ED0006" stroke-width="2.5"/>
  <text x="204" y="242" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">IDLE · 待机</text>
  <text x="204" y="282" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">笑虾虾正面友好待机</text>
  <text x="204" y="314" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">大号红麦克风 · 按住说话</text>
  <rect x="86" y="340" width="236" height="48" rx="14" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="204" y="371" text-anchor="middle" fill="#FF8A8E" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">按下即锁定左右切页</text>

  <!-- Arrow IDLE -> LISTENING -->
  <line x1="348" y1="264" x2="466" y2="264" stroke="#FF4D57" stroke-width="3" marker-end="url(#arrRed)"/>
  <text x="407" y="246" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">按住麦克风</text>

  <!-- Arrow LISTENING -> IDLE (Cancel / Too Short) -->
  <line x1="470" y1="336" x2="352" y2="336" stroke="#9BB0BC" stroke-width="2.5" stroke-dasharray="6 5" marker-end="url(#arrWhite)"/>
  <text x="411" y="364" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="17">上滑取消 / 过短</text>

  <!-- 2. LISTENING Box -->
  <rect x="476" y="190" width="286" height="220" rx="26" fill="#131E29" stroke="#6ED3C5" stroke-width="2.5"/>
  <text x="619" y="242" text-anchor="middle" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">LISTENING · 聆听</text>
  <text x="619" y="282" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">笑虾虾倾听 · 动态声波</text>
  <text x="619" y="314" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">状态「我在听」· 松开结束</text>
  <rect x="498" y="340" width="242" height="48" rx="14" fill="#0B1620" stroke="#6ED3C5" stroke-width="1.5"/>
  <text x="619" y="371" text-anchor="middle" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">零语音转文字实时字幕</text>

  <!-- Arrow LISTENING -> THINKING -->
  <line x1="766" y1="300" x2="884" y2="300" stroke="#6ED3C5" stroke-width="3" marker-end="url(#arrTeal)"/>
  <text x="825" y="282" text-anchor="middle" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">松开提交</text>

  <!-- 3. THINKING Box -->
  <rect x="894" y="190" width="280" height="220" rx="26" fill="#131E29" stroke="#365374" stroke-width="2.5"/>
  <text x="1034" y="242" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="30" font-weight="700">THINKING · 思考</text>
  <text x="1034" y="282" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">切换为 curious 表情</text>
  <text x="1034" y="314" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">三点轻动效 ·「想一想…」</text>
  <rect x="916" y="340" width="236" height="48" rx="14" fill="#0B1620" stroke="#2B425C" stroke-width="1.5"/>
  <text x="1034" y="371" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">不展示模型/API 工程术语</text>

  <!-- Arrow THINKING -> SPEAKING -->
  <line x1="1178" y1="270" x2="1282" y2="270" stroke="#FAF7F0" stroke-width="3" marker-end="url(#arrWhite)"/>
  <text x="1230" y="252" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">收到回答</text>

  <!-- 4. SPEAKING Box -->
  <rect x="1290" y="180" width="256" height="250" rx="26" fill="#131E29" stroke="#FAF7F0" stroke-width="2.5"/>
  <text x="1418" y="232" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="28" font-weight="700">SPEAKING · 回答</text>
  <text x="1418" y="272" text-anchor="middle" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19" font-weight="600">笑虾虾说话 + 律动声波</text>
  <text x="1418" y="304" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">36/28px 核心答案 2–3 行</text>
  <text x="1418" y="336" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">语音播报完整详细内容</text>
  <rect x="1310" y="358" width="216" height="50" rx="14" fill="#2A1219" stroke="#ED0006" stroke-width="1.5"/>
  <text x="1418" y="390" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">按住打断 → 立即重录</text>

  <!-- BARGE-IN LOOP: SPEAKING top -> LISTENING top -->
  <path d="M 1418 176 L 1418 134 L 619 134 L 619 182" fill="none" stroke="#FF4D57" stroke-width="3" marker-end="url(#arrRed)"/>
  <rect x="750" y="114" width="540" height="38" rx="19" fill="#2A1219" stroke="#FF4D57" stroke-width="1.5"/>
  <text x="1020" y="140" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19" font-weight="600">播报中按住打断：停止 TTS 并直接进入新一轮录音</text>

  <!-- END OF SPEECH & SUCCESS RETURN BUS -> IDLE -->
  <path d="M 1360 434 L 1360 478 L 204 478 L 204 418" fill="none" stroke="#9BB0BC" stroke-width="2.5" stroke-dasharray="7 5" marker-end="url(#arrWhite)"/>
  <path d="M 940 554 L 940 478" fill="none" stroke="#8AD4B5" stroke-width="2.5" stroke-dasharray="6 5"/>
  <rect x="575" y="459" width="350" height="36" rx="18" fill="#131E29" stroke="#365374" stroke-width="1.5"/>
  <text x="750" y="483" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">播报/完成静默超时 → 返回待机态</text>

  <!-- THINKING -> SUCCESS -->
  <path d="M 1045 414 L 1045 550" fill="none" stroke="#8AD4B5" stroke-width="3" marker-end="url(#arrJade)"/>
  <text x="1152" y="520" fill="#8AD4B5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">提醒 / 待办创建成功</text>

  <!-- 5. SUCCESS Box -->
  <rect x="880" y="558" width="330" height="190" rx="24" fill="#131E29" stroke="#8AD4B5" stroke-width="2.5"/>
  <text x="1045" y="608" text-anchor="middle" fill="#8AD4B5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="28" font-weight="700">SUCCESS · 任务完成</text>
  <text x="1045" y="646" text-anchor="middle" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">笑虾虾恢复开心表情</text>
  <text x="1045" y="678" text-anchor="middle" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">「提醒已设置」「记好啦！」</text>
  <text x="1045" y="714" text-anchor="middle" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">显示简短任务与时间 · 结束回待机</text>

  <!-- ERROR Box (widened for comfortable margin) -->
  <rect x="230" y="558" width="590" height="220" rx="24" fill="#131E29" stroke="#E6A94A" stroke-width="2.5"/>
  <text x="525" y="606" text-anchor="middle" fill="#E6A94A" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="28" font-weight="700">ERROR · 友好异常状态（零错误码）</text>
  <text x="262" y="648" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">• 麦不可用：麦克风不可用    • 断网：网络开小差了</text>
  <text x="262" y="680" fill="#FAF7F0" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">• 未听清：没听清，再说一次  • 失败：再试一次吧</text>
  <text x="262" y="714" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="19">• TTS 失败：保留屏幕回答文本 + 简短「语音播报不可用」</text>
  <text x="525" y="754" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">任意异常支持「按住重试」直接发起新录音</text>

  <!-- LISTENING/THINKING/SPEAKING -> ERROR arrows -->
  <path d="M 619 414 L 619 550" fill="none" stroke="#E6A94A" stroke-width="2.5" marker-end="url(#arrAmber)"/>
  <text x="634" y="528" text-anchor="start" fill="#E6A94A" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18" font-weight="600">麦不可用 / 没听清 / 断网</text>

  <path d="M 1480 434 L 1480 806 L 525 806 L 525 784" fill="none" stroke="#E6A94A" stroke-width="2.5" marker-end="url(#arrAmber)"/>
  <rect x="850" y="788" width="320" height="34" rx="17" fill="#131E29" stroke="#E6A94A" stroke-width="1.5"/>
  <text x="1010" y="811" text-anchor="middle" fill="#E6A94A" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="18">TTS 播报失败 → 保留屏幕答案</text>

  <!-- ERROR -> LISTENING retry -->
  <path d="M 230 630 L 180 630 L 180 510 L 555 510 L 555 418" fill="none" stroke="#FF4D57" stroke-width="2.5" marker-end="url(#arrRed)"/>
  <rect x="122" y="556" width="116" height="34" rx="17" fill="#2A1219" stroke="#FF4D57" stroke-width="1.5"/>
  <text x="180" y="579" text-anchor="middle" fill="#FFB4B8" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="17" font-weight="600">按住重试</text>

  <!-- Footer: Compression & Invariants -->
  <rect x="64" y="858" width="1482" height="140" rx="22" fill="#101A26" stroke="#2B425C" stroke-width="1.5"/>
  <text x="96" y="898" fill="#6ED3C5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="22" font-weight="700">屏幕摘要展示与信息一致性原则（Voice First, Visual Feedback Second）</text>
  <text x="96" y="936" fill="#D4DFE5" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">• 天气单行摘要  |  行情关键价/涨跌  |  复杂问题 2–3 行核心结论（28–36px，不滚屏不缩字）  |  待办提醒结果</text>
  <text x="96" y="970" fill="#9BB0BC" font-family="PingFang SC, Noto Sans SC, sans-serif" font-size="20">• 屏幕摘要必须与语音播报内容完全一致，绝不改变事实；严格隔离：左/右滑切四模块、上滑进设置、按住麦克风绝对不误切页</text>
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

    items = [
        ("voice_idle", "IDLE · 待机（按住说话）"),
        ("voice_listening", "LISTENING · 我在听（零字幕）"),
        ("voice_thinking", "THINKING · 想一想（curious）"),
        ("voice_speaking", "SPEAKING · 回答核心摘要"),
        ("voice_speaking_long", "SPEAKING · 复杂结论（不滚屏）"),
        ("voice_success", "SUCCESS · 提醒已设置"),
        ("voice_error_network", "ERROR · 网络开小差了"),
        ("voice_error_tts", "ERROR · TTS 失败保留文本"),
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
        "笑虾虾语音助手 · Voice-First 全八态界面总览（1:1 480×480 原生像素）",
        fill=(250, 247, 240),
        font=title_font,
    )
    draw.text(
        (gx, 62),
        "笑虾虾形象化身  |  无转录字幕 · 无聊天气泡  |  Push-to-Talk 支持播报打断  |  大字号核心回答摘要",
        fill=(110, 211, 197),
        font=small_font,
    )
    for idx, (key, cap) in enumerate(items):
        r, c = divmod(idx, cols)
        x = gx + c * (480 + gap_x)
        y = gy + r * (480 + gap_y)
        draw.text((x, y - 30), cap, fill=(212, 223, 229), font=label_font)
        draw.rectangle([x - 2, y - 2, x + 481, y + 481], outline=(54, 83, 116), width=2)
        tile = Image.open(SCREENS_DIR / f"{key}.png").convert("RGB")
        gal.paste(tile, (x, y))
    gal.save(PREVIEWS_DIR / "voice_states_gallery.png")

    # Dark OLED Physical Bezel 1:1 Preview (IDLE + SPEAKING)
    idle_im = Image.open(SCREENS_DIR / "voice_idle.png").convert("RGB")
    spk_im = Image.open(SCREENS_DIR / "voice_speaking.png").convert("RGB")
    bw, bh = 1220, 720
    dev = Image.new("RGB", (bw, bh), (6, 9, 14))
    dd = ImageDraw.Draw(dev)
    dd.text(
        (48, 28),
        "2.16 英寸 AMOLED 深色真机模拟预览（笑虾虾语音助手 · 1:1 480×480 原生像素）",
        fill=(250, 247, 240),
        font=title_font,
    )
    dd.text(
        (48, 68),
        "左侧：IDLE 待机态（笑虾虾 + 大红麦克风按住说话）      右侧：SPEAKING 回答态（声波 + 简洁结论 + 按住打断）",
        fill=(155, 176, 188),
        font=small_font,
    )
    for idx, (im, cap) in enumerate([(idle_im, "笑虾虾 · IDLE 待机"), (spk_im, "笑虾虾 · SPEAKING 回答")]):
        bx = 54 + idx * 576
        by = 114
        dd.rounded_rectangle([bx, by, bx + 536, by + 536], radius=64, fill=(18, 21, 28), outline=(52, 58, 70), width=3)
        dd.rounded_rectangle([bx + 14, by + 14, bx + 522, by + 522], radius=54, fill=(5, 7, 10))
        dev.paste(im, (bx + 28, by + 28))
        dd.text((bx + 168, by + 554), cap, fill=(226, 232, 240), font=label_font)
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
        DIAGRAMS_DIR / "voice_state_machine.png",
        PREVIEWS_DIR / "voice_states_gallery.png",
        PREVIEWS_DIR / "device_preview_dark_oled.png",
        TOP_SCREENS_DIR / "04_voice_v2_idle.png",
        TOP_SCREENS_DIR / "04_voice_v2_listening.png",
        TOP_SCREENS_DIR / "04_voice_v2_thinking.png",
        TOP_SCREENS_DIR / "04_voice_v2_speaking.png",
    ):
        if not p.is_file():
            raise AssertionError(f"Missing {p}")
        with Image.open(p) as im:
            print(f"[PASS] {p.relative_to(REPO_ROOT)}  size={im.size[0]}x{im.size[1]}  bytes={p.stat().st_size}")


def main() -> int:
    for d in (SOURCE_DIR, SCREENS_DIR, DIAGRAMS_DIR, PREVIEWS_DIR, TOP_SCREENS_DIR):
        d.mkdir(parents=True, exist_ok=True)

    uris = {
        "front": load_data_uri("style_guide/base_front_1024.png"),
        "3quarter": load_data_uri("style_guide/base_3quarter_1024.png"),
        "curious": load_data_uri("static/curious.png"),
        "happy_01": load_data_uri("animation/happy/happy_01.png"),
        "happy": load_data_uri("static/happy.png"),
    }
    screens = build_screens(uris)

    jobs: list[tuple[Path, Path, int, int]] = []
    for key, (html, out_png) in screens.items():
        src = SOURCE_DIR / f"{key}.html"
        src.write_text(html, encoding="utf-8")
        jobs.append((src, out_png, 480, 480))

    sm_svg = DIAGRAMS_DIR / "voice_state_machine.svg"
    sm_svg.write_text(build_state_machine_svg(), encoding="utf-8")
    sm_png = DIAGRAMS_DIR / "voice_state_machine.png"
    jobs.append((sm_svg, sm_png, 1600, 1040))

    with ThreadPoolExecutor(max_workers=4) as pool:
        futs = [pool.submit(render_with_chrome, inp, out, w, h) for inp, out, w, h in jobs]
        for fut in as_completed(futs):
            fut.result()

    compose_previews()
    shutil.copy2(SCREENS_DIR / "voice_idle.png", TOP_SCREENS_DIR / "04_voice_v2_idle.png")
    shutil.copy2(SCREENS_DIR / "voice_listening.png", TOP_SCREENS_DIR / "04_voice_v2_listening.png")
    shutil.copy2(SCREENS_DIR / "voice_thinking.png", TOP_SCREENS_DIR / "04_voice_v2_thinking.png")
    shutil.copy2(SCREENS_DIR / "voice_speaking.png", TOP_SCREENS_DIR / "04_voice_v2_speaking.png")
    audit_outputs(screens)
    return 0


if __name__ == "__main__":
    sys.exit(main())
