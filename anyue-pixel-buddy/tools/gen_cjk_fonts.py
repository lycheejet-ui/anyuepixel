#!/usr/bin/env python3
"""从 Noto Sans SC 构建期生成 ANYUE Pixel Buddy 的 LVGL 9 CJK 字体。

生成文件：
  main/ui/assets/fonts/font_anyue_cjk_18.c    18px 4bpp 压缩字库（完整 GB2312 + 标点 + ASCII + 静态 UI 兜底）
  main/ui/assets/fonts/font_anyue_body_24.c   24px 4bpp 压缩字库（扫描静态 UI + 高频中文/粤语/黄历/城市/行情子集 + ASCII）
  main/ui/assets/fonts/font_anyue_title_30.c  30px 4bpp 压缩字库（扫描静态 UI + 标题/城市/天气/语音状态子集 + ASCII）
  main/ui/assets/fonts/font_anyue_num_34.c    34px 4bpp 压缩字库（涨跌幅、中等重点数字与符号）
  main/ui/assets/fonts/font_anyue_num_88.c    88px 4bpp 压缩字库（天气主温度、公历日月大数字、行情大价格）

用法：
  python3 tools/gen_cjk_fonts.py [--font /path/to/NotoSansSC-Regular.otf] [--dry-run]
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

_HERE = Path(__file__).resolve().parent
PROJ_ROOT = _HERE.parent
MAIN_DIR = PROJ_ROOT / "main"
OUT_DIR = MAIN_DIR / "ui" / "assets" / "fonts"

DEFAULT_FONT_CANDIDATES = [
    Path("/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf"),
    Path.home() / "Library" / "Fonts" / "NotoSansSC-Regular.otf",
    Path("/Users/JethroLai/Library/Fonts/NotoSansCJKsc-Regular.otf"),
    Path.home() / "Library" / "Fonts" / "NotoSansCJKsc-Regular.otf",
]

# 产品静态 UI 与高频状态词汇（同时用于 18px 补充覆盖及最终覆盖率强制校验）
CURATED_UI_STRINGS = (
    "广州安粤信息科技有限公司"
    "悦先行 笑虾虾"
    "天气与日历 股票行情 笑虾虾语音 系统设置"
    "哈哈 早晨好 你来啦 该休息啦 醒来啦 咦 哇"
    "星期日 星期一 星期二 星期三 星期四 星期五 星期六"
    "年月日时分秒周天"
    "农历闰正二三四五六七八九十冬腊月初廿"
    "宜忌祭祀出行动土安葬嫁娶开市祈福沐浴理发纳采栽种搬迁安床"
    "晴 少云 多云 阴 小雨 中雨 大雨 暴雨 阵雨 雷阵雨 雷雨 雪 小雪 中雪 大雪 雾 霾 沙尘 微风 大风 晴夜 待接入 待同步 同步中"
    "广州 深圳 北京 上海 杭州 成都 武汉 香港 重庆 南京 苏州 天津 西安 长沙 东莞 佛山 珠海 厦门"
    "最高 最低 缓存 离线 未配置 等待校时 联网后自动同步时间 今日日历 宜忌暂未同步 宜忌同步中"
    "上证指数 腾讯控股 高通 浦发银行 平安银行 实时 延迟 休市 异常 输入代码 清空 退格 取消 查询 确认"
    "按住说话 松开提交 松开结束 我在听 想一想 按住打断 按住重试 记好啦 网络开小差了 再试一次吧 没听清 语音播报不可用 麦克风不可用"
    "屏幕亮度 扬声器音量 静音 已静音 无线网络 自动息屏 天气城市 电池续航 立即息屏 系统关机 硬件诊断与系统信息 返回 打开 检测中 外接供电 已充满 充电中 供电中 正在充电 续航估算中 外接电源运行 秒分钟小时"
    "℃，。、；：？！“”‘’（）【】《》—…·～°±×÷¥￥▼"
)

NUM_34_CHARS = "0123456789.+-()%:°/ "
NUM_88_CHARS = "0123456789.+-:° "


def find_font_file(user_font: str | None) -> Path:
    if user_font:
        p = Path(user_font).expanduser().resolve()
        if not p.is_file():
            raise FileNotFoundError(f"指定的字体文件不存在: {p}")
        return p
    for cand in DEFAULT_FONT_CANDIDATES:
        if cand.is_file():
            return cand
    raise FileNotFoundError(
        "未在默认路径找到 Noto Sans SC 字体，请使用 --font 指定 NotoSansSC-Regular.otf"
    )


def collect_gb2312_chars() -> tuple[set[int], set[int]]:
    """收集完整 GB2312-80 一/二级汉字（区 0xB0..0xF7）及常用符号（区 0xA1..0xA3）。"""
    hanzi: set[int] = set()
    punct: set[int] = set()

    for lead in range(0xA1, 0xA4):
        for trail in range(0xA1, 0xFF):
            try:
                ch = bytes([lead, trail]).decode("gb2312")
            except UnicodeDecodeError:
                continue
            if len(ch) == 1:
                punct.add(ord(ch))

    for lead in range(0xB0, 0xF8):
        for trail in range(0xA1, 0xFF):
            try:
                ch = bytes([lead, trail]).decode("gb2312")
            except UnicodeDecodeError:
                continue
            if len(ch) == 1:
                hanzi.add(ord(ch))

    return hanzi, punct


def scan_source_non_ascii_chars() -> set[int]:
    """扫描 main/ui 与 main/services 中的 C/H 源码，提取静态 UI 字符串中的非 ASCII 字符。"""
    found: set[int] = set()
    str_re = re.compile(r'"((?:[^"\\]|\\.)*)"')
    scan_dirs = [MAIN_DIR / "ui", MAIN_DIR / "services", MAIN_DIR / "app_main.c"]

    files: list[Path] = []
    for entry in scan_dirs:
        if entry.is_file():
            files.append(entry)
        elif entry.is_dir():
            for ext in ("*.c", "*.h"):
                for p in entry.rglob(ext):
                    # 跳过自动生成的字体目录，避免自引用循环
                    if "assets/fonts" in p.as_posix():
                        continue
                    files.append(p)

    for path in files:
        text = path.read_text(encoding="utf-8", errors="ignore")
        # 剔除块注释与单行注释，仅保留实际字符串字面量
        no_block = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
        no_comments = re.sub(r"//.*", "", no_block)
        for m in str_re.finditer(no_comments):
            for ch in m.group(1):
                cp = ord(ch)
                if cp > 0x7E:
                    found.add(cp)
    return found


def ascii_printable() -> set[int]:
    return set(range(0x20, 0x7F))


def codepoints_to_ranges_arg(cps: set[int]) -> str:
    """将码点集合合并为 lv_font_conv 的紧凑十六进制 -r 区间参数。"""
    if not cps:
        return ""
    sorted_cps = sorted(cps)
    ranges: list[str] = []
    start = prev = sorted_cps[0]
    for cp in sorted_cps[1:]:
        if cp == prev + 1:
            prev = cp
        else:
            ranges.append(f"0x{start:X}" if start == prev else f"0x{start:X}-0x{prev:X}")
            start = prev = cp
    ranges.append(f"0x{start:X}" if start == prev else f"0x{start:X}-0x{prev:X}")
    return ",".join(ranges)


def resolve_lv_font_conv_cmd() -> list[str]:
    direct = shutil.which("lv_font_conv")
    if direct:
        return [direct]
    npx = shutil.which("npx")
    if npx:
        return [npx, "--yes", "lv_font_conv"]
    raise RuntimeError("未找到 lv_font_conv 或 npx，请先安装 Node.js / lv_font_conv")


def inspect_generated_c(c_path: Path, required_cps: set[int]) -> dict[str, int | list[int]]:
    """解析 lv_font_conv 输出 C 文件，核对实际导出的 Unicode 码点与位图字节数。"""
    text = c_path.read_text(encoding="utf-8")

    bm_match = re.search(r"glyph_bitmap\[\]\s*=\s*\{(.*?)\};", text, flags=re.S)
    bitmap_bytes = 0
    if bm_match:
        bitmap_bytes = len(re.findall(r"0x[0-9a-fA-F]+", bm_match.group(1)))

    # 从 lv_font_fmt_txt_cmap_t 条目提取 range_start, range_length 与可选 unicode_list
    covered: set[int] = set()
    # 先解析 unicode_list_N 数组
    ulists: dict[str, list[int]] = {}
    for um in re.finditer(r"static const uint16_t (unicode_list_\d+)\[\]\s*=\s*\{(.*?)\};", text, flags=re.S):
        name = um.group(1)
        vals = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", um.group(2))]
        ulists[name] = vals

    cmaps_m = re.search(r"static const lv_font_fmt_txt_cmap_t cmaps\[\]\s*=\s*\{(.*?)\};", text, flags=re.S)
    if cmaps_m:
        entry_re = re.compile(
            r"\{\s*\.range_start\s*=\s*(\d+),\s*\.range_length\s*=\s*(\d+),.*?"
            r"\.unicode_list\s*=\s*(NULL|unicode_list_\d+)",
            flags=re.S,
        )
        for em in entry_re.finditer(cmaps_m.group(1)):
            r_start = int(em.group(1))
            r_len = int(em.group(2))
            u_name = em.group(3)
            if u_name == "NULL":
                for cp in range(r_start, r_start + r_len):
                    covered.add(cp)
            else:
                for off in ulists.get(u_name, []):
                    covered.add(r_start + off)

    missing = sorted(required_cps - covered)
    return {
        "file_bytes": c_path.stat().st_size,
        "bitmap_bytes": bitmap_bytes,
        "covered_count": len(covered),
        "missing": missing,
    }


def run_lv_font_conv(base_cmd: list[str], font_path: Path, size: int, cps: set[int], out_c: Path) -> None:
    ranges_arg = codepoints_to_ranges_arg(cps)
    cmd = [
        *base_cmd,
        "--font", str(font_path),
        "--size", str(size),
        "--bpp", "4",
        "--format", "lvgl",
        "--lv-include", "lvgl.h",
        "--no-kerning",
        "-r", ranges_arg,
        "-o", str(out_c),
    ]
    print(f"[gen_cjk_fonts] 正在生成 {out_c.name} (size={size}px, 目标码点数={len(cps)})...")
    subprocess.run(cmd, check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="生成 ANYUE Pixel Buddy LVGL 9 CJK 字体")
    parser.add_argument("--font", help="Noto Sans SC OTF/TTF 路径")
    parser.add_argument("--dry-run", action="store_true", help="仅统计字符集而不执行转换")
    args = parser.parse_args()

    font_path = find_font_file(args.font)
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    gb_hanzi, gb_punct = collect_gb2312_chars()
    scanned_ui = scan_source_non_ascii_chars()
    curated_body = {ord(c) for c in CURATED_UI_STRINGS if not c.isspace()}
    static_required = scanned_ui | curated_body

    body_18_cps = ascii_printable() | gb_hanzi | gb_punct | static_required
    highres_cjk_cps = ascii_printable() | static_required
    num_34_cps = {ord(c) for c in NUM_34_CHARS}
    num_88_cps = {ord(c) for c in NUM_88_CHARS}

    print(f"字体源: {font_path}")
    print(f"GB2312 汉字数: {len(gb_hanzi)}, GB2312 标点数: {len(gb_punct)}")
    print(f"静态 UI 扫描非 ASCII 字符数: {len(scanned_ui)}, 静态必选集合(含标点): {len(static_required)}")
    print(f"18px 兜底全字库码点数: {len(body_18_cps)}")
    print(f"24px 正文 / 30px 标题码点数: {len(highres_cjk_cps)}")
    print(f"34px / 88px 大数字码点数: {len(num_34_cps)} / {len(num_88_cps)}")

    if args.dry_run:
        return 0

    base_cmd = resolve_lv_font_conv_cmd()
    out_18 = OUT_DIR / "font_anyue_cjk_18.c"
    out_24 = OUT_DIR / "font_anyue_body_24.c"
    out_30 = OUT_DIR / "font_anyue_title_30.c"
    out_34 = OUT_DIR / "font_anyue_num_34.c"
    out_88 = OUT_DIR / "font_anyue_num_88.c"

    run_lv_font_conv(base_cmd, font_path, 18, body_18_cps, out_18)
    run_lv_font_conv(base_cmd, font_path, 24, highres_cjk_cps, out_24)
    run_lv_font_conv(base_cmd, font_path, 30, highres_cjk_cps, out_30)
    run_lv_font_conv(base_cmd, font_path, 34, num_34_cps, out_34)
    run_lv_font_conv(base_cmd, font_path, 88, num_88_cps, out_88)

    specs = [
        ("font_anyue_cjk_18.c", out_18, body_18_cps, static_required),
        ("font_anyue_body_24.c", out_24, highres_cjk_cps, static_required),
        ("font_anyue_title_30.c", out_30, highres_cjk_cps, static_required),
        ("font_anyue_num_34.c", out_34, num_34_cps, num_34_cps),
        ("font_anyue_num_88.c", out_88, num_88_cps, num_88_cps),
    ]

    print("\n=== 生成覆盖率报告 ===")
    for name, path, req_all, req_must in specs:
        info = inspect_generated_c(path, req_must)
        print(
            f"{name:22s} {info['file_bytes']:8d} B 源码, "
            f"{info['bitmap_bytes']:7d} B 位图, "
            f"码点 {info['covered_count']} / {len(req_all)}"
        )
        missing = info["missing"]
        assert isinstance(missing, list)
        if missing:
            chars = "".join(chr(c) for c in missing)
            print(f"错误: {name} 缺失必选字符: {chars}", file=sys.stderr)
            return 1

    print("校验通过：所有高分字体静态 UI 中文与大数字字符覆盖率 100%。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
