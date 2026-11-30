#!/usr/bin/env python3
"""从 Noto Sans SC 构建期生成 ANYUE Pixel Buddy 的 LVGL 9 CJK 字体。

生成文件：
  main/ui/assets/fonts/font_anyue_cjk_18.c    18px 4bpp 压缩字库（完整 GB2312 + 标点 + ASCII + 静态 UI）
  main/ui/assets/fonts/font_anyue_title_22.c  22px 4bpp 压缩字库（产品静态 UI 标题子集 + ASCII）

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
    "悦先行"
    "小悦"
    "数字宠物 时钟天气 股票行情 语音助手"
    "小悦 天气 行情 语音 设置"
    "星期日 星期一 星期二 星期三 星期四 星期五 星期六"
    "年月日时分秒周天"
    "晴 少云 多云 阴 小雨 中雨 大雨 暴雨 阵雨 雷阵雨 雷雨 雪 小雪 中雪 大雪 雾 霾 沙尘 微风 大风 未知"
    "广州 深圳 北京 上海 杭州 成都 武汉 香港 重庆 南京 苏州 天津 西安 长沙 东莞 佛山 珠海 厦门"
    "体感 湿度 实时 已更新 数据已过期 离线 缓存 无数据 未配置网关 正在获取 获取失败 刷新 切换城市 城市选择 取消 返回"
    "时间未同步 等待校时 本地走时 已同步 证书错误 城市无效 服务异常 解析异常 即将上线"
    "上证指数 涨跌 延迟 行情"
    "按住说话 待办 提醒 记事 确认 删除 轻触 滑动 摇晃 心情 等级"
    "未启动 等待网络 同步失败"
    "℃，。、；：？！“”‘’（）【】《》—…·～°±×÷¥￥▼"
)

# 22px 标题字体：仅保留产品静态 UI 标题、品牌、常见城市/天气词与 ASCII，控Flash体积
CURATED_TITLE_22_STRINGS = (
    "悦先行 小悦"
    "数字宠物 时钟天气 股票行情 语音助手"
    "广州 深圳 北京 上海 杭州 成都 武汉 香港"
    "晴 少云 多云 阴 小雨 中雨 大雨 暴雨 阵雨 雷阵雨 雷雨 雪 雾 霾 沙尘 微风 大风 未知"
    "设置 网络 诊断 城市选择 即将上线 实时 离线 暂无天气数据"
    "℃°·，。：！？（）-"
)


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
    title_22_cps = ascii_printable() | {ord(c) for c in CURATED_TITLE_22_STRINGS if not c.isspace()}

    print(f"字体源: {font_path}")
    print(f"GB2312 汉字数: {len(gb_hanzi)}, GB2312 标点数: {len(gb_punct)}")
    print(f"静态 UI 扫描非 ASCII 字符数: {len(scanned_ui)}, 静态必选集合(含标点): {len(static_required)}")
    print(f"18px 正文字库总码点数: {len(body_18_cps)}")
    print(f"22px 标题字库总码点数: {len(title_22_cps)}")

    if args.dry_run:
        return 0

    base_cmd = resolve_lv_font_conv_cmd()
    out_18 = OUT_DIR / "font_anyue_cjk_18.c"
    out_22 = OUT_DIR / "font_anyue_title_22.c"

    run_lv_font_conv(base_cmd, font_path, 18, body_18_cps, out_18)
    run_lv_font_conv(base_cmd, font_path, 22, title_22_cps, out_22)

    info_18 = inspect_generated_c(out_18, static_required)
    info_22 = inspect_generated_c(out_22, title_22_cps)

    print("\n=== 生成覆盖率报告 ===")
    print(
        f"font_anyue_cjk_18.c:   {info_18['file_bytes']} B 源码, "
        f"{info_18['bitmap_bytes']} B 压缩位图, "
        f"导出码点 {info_18['covered_count']} / 请求 {len(body_18_cps)} "
        f"({100.0 * info_18['covered_count'] / len(body_18_cps):.2f}%)"
    )
    print(
        f"font_anyue_title_22.c: {info_22['file_bytes']} B 源码, "
        f"{info_22['bitmap_bytes']} B 压缩位图, "
        f"导出码点 {info_22['covered_count']} / 请求 {len(title_22_cps)} "
        f"({100.0 * info_22['covered_count'] / len(title_22_cps):.2f}%)"
    )

    missing_18 = info_18["missing"]
    missing_22 = info_22["missing"]
    assert isinstance(missing_18, list) and isinstance(missing_22, list)

    if missing_18:
        chars = "".join(chr(c) for c in missing_18)
        print(f"错误: 18px 字库缺失静态 UI 必选字符: {chars}", file=sys.stderr)
        return 1
    if missing_22:
        chars = "".join(chr(c) for c in missing_22)
        print(f"错误: 22px 标题字库缺失目标字符: {chars}", file=sys.stderr)
        return 1

    print("校验通过：所有产品 UI 静态中文字符覆盖率 100%。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
