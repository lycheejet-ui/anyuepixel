#!/usr/bin/env python3
"""从 Noto Sans SC Medium (500) 与 SemiBold (600) 构建期生成 ANYUE Pixel Buddy 2.16 英寸专属字库。

字重与字阶（全量 4bpp RLE 压缩，保持单线程安全解码）：
  font_anyue_cjk_22.c    22px Medium   (全量 GB2312 + 标点 + ASCII + 静态 UI 兜底)
  font_anyue_sub_24.c    24px Medium   (辅助说明、状态词、副标题、代码标号)
  font_anyue_body_30.c   30px Medium   (主要中文正文、语音回答、Wi-Fi SSID、按键文字)
  font_anyue_label_32.c  32px SemiBold (设置项标题、重要选中值、主操作按钮)
  font_anyue_title_36.c  36px SemiBold (页面主标题、城市/星期/证券名/大号涨跌)
  font_anyue_num_56.c    56px SemiBold (中等大数字：设置读数、长价格降档、电压)
  font_anyue_num_96.c    96px SemiBold (核心主数值：实时温度、公历日月、主股价、电量 SOC)
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

_HERE = Path(__file__).resolve().parent
PROJ_ROOT = _HERE.parent
MAIN_DIR = PROJ_ROOT / "main"
OUT_DIR = MAIN_DIR / "ui" / "assets" / "fonts"

MEDIUM_FONT_CANDIDATES = [
    Path("/Users/JethroLai/Library/Fonts/NotoSansSC-Medium.ttf"),
    Path.home() / "Library" / "Fonts" / "NotoSansSC-Medium.ttf",
    Path("/Users/JethroLai/Library/Fonts/SourceHanSansSC-Medium.otf"),
    Path.home() / "Library" / "Fonts" / "SourceHanSansSC-Medium.otf",
    Path("/Users/JethroLai/Library/Fonts/NotoSansSC-Regular.otf"),
]

SEMIBOLD_FONT_CANDIDATES = [
    Path("/Users/JethroLai/Library/Fonts/NotoSansSC-SemiBold.ttf"),
    Path.home() / "Library" / "Fonts" / "NotoSansSC-SemiBold.ttf",
    Path("/Users/JethroLai/Library/Fonts/NotoSansSC-Medium.ttf"),
    Path.home() / "Library" / "Fonts" / "NotoSansSC-Medium.ttf",
    Path("/Users/JethroLai/Library/Fonts/SourceHanSansSC-Medium.otf"),
]

# 产品静态 UI、高分状态词汇及诊断校验字符集合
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
    "最高 最低 缓存 离线 未配置 等待校时 联网后自动同步时间 联网后自动同步 今日日历 宜忌暂未同步 宜忌同步中"
    "湿度 AQI 更新于 已过期 离线缓存 暂无天气数据 等待联网更新 配额受限 限流 返回 ▼"
    "选择城市 珠三角九市 全国主要城市 当前 直辖市 特别行政区"
    "广州 深圳 珠海 佛山 惠州 东莞 中山 江门 肇庆 北京 上海 天津 重庆 成都 杭州 南京 武汉 西安 苏州 郑州 长沙 合肥 济南 青岛 厦门 福州 南昌 南宁 昆明 贵阳 海口 三亚 沈阳 大连 长春 哈尔滨 石家庄 太原 兰州 西宁 乌鲁木齐 呼和浩特 拉萨 宁波 无锡 温州 香港 澳门"
    "广东 四川 浙江 江苏 湖北 陕西 河南 湖南 安徽 山东 福建 江西 广西 云南 贵州 海南 辽宁 吉林 黑龙江 河北 山西 甘肃 青海 新疆 内蒙古 西藏"
    "上证指数 腾讯控股 高通 浦发银行 平安银行 实时 延迟 休市 异常 输入代码 清空 退格 取消 查询 确认"
    "支持位A股或快捷切换"
    "按住说话 松开提交 松开结束 我在听 想一想 按住打断 按住重试 记好啦 网络开小差了 再试一次吧 没听清 语音播报不可用 麦克风不可用"
    "屏幕亮度 扬声器音量 声音与音量 静音 静音模式 已静音 无线网络 自动息屏 天气城市 电池与续航 电池续航 电池电压 预计剩余续航 估算"
    "立即息屏 系统关机 系统与诊断 硬件诊断与系统信息 打开硬件与字体诊断 返回 打开 查看 当前 拖动或点按调节亮度 音量"
    "检测中 外接供电 已充满 充电中 供电中 正在充电 续航估算中 外接电源运行 使用电池 秒分钟小时约"
    "附近网络 扫描 断开 忘记 连接 已关闭 未连接 重连 已连接 扫描中 连接中 重连中 未就绪 请先开启无线网络 暂未发现网络 正在扫描"
    "输入密码 显示 隐藏 符号 大小 空格 加密 开放 强 中 弱 未输入密码 无已保存网络 密码已清除 请选择"
    "设备名称 屏幕规格 系统框架 无线地址 硬件温度"
    "中华人民共和国 广州天气晴朗 字体渲染测试"
    "℃，。、；：？！“”‘’（）【】《》—…·～°±×÷¥￥▼"
)

NUM_56_CHARS = "0123456789.+-()%:°/ V"
NUM_96_CHARS = "0123456789.+-:°% "


def find_font_file(user_font: str | None, candidates: list[Path], label: str) -> Path:
    if user_font:
        p = Path(user_font).expanduser().resolve()
        if not p.is_file():
            raise FileNotFoundError(f"指定的 {label} 字体文件不存在: {p}")
        return p
    for cand in candidates:
        if cand.is_file():
            return cand
    raise FileNotFoundError(f"未找到 {label} 字体源，请检查字体目录或显式传入参数")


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
                    if "assets/fonts" in p.as_posix():
                        continue
                    files.append(p)

    for path in files:
        text = path.read_text(encoding="utf-8", errors="ignore")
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
    text = c_path.read_text(encoding="utf-8")

    bm_match = re.search(r"glyph_bitmap\[\]\s*=\s*\{(.*?)\};", text, flags=re.S)
    bitmap_bytes = len(re.findall(r"0x[0-9a-fA-F]+", bm_match.group(1))) if bm_match else 0

    covered: set[int] = set()
    ulists: dict[str, list[int]] = {}
    for um in re.finditer(r"static const uint16_t (unicode_list_\d+)\[\]\s*=\s*\{(.*?)\};", text, flags=re.S):
        vals = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", um.group(2))]
        ulists[um.group(1)] = vals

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
    print(f"[gen_cjk_fonts] 正在生成 {out_c.name} (font={font_path.name}, size={size}px, 码点={len(cps)})...")
    subprocess.run(cmd, check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="生成 ANYUE Pixel Buddy 2.16寸 LVGL 9 Medium/SemiBold CJK 字体")
    parser.add_argument("--font-medium", help="Noto Sans SC Medium (500) 路径")
    parser.add_argument("--font-semibold", help="Noto Sans SC SemiBold (600) 路径")
    parser.add_argument("--dry-run", action="store_true", help="仅统计字符集而不执行转换")
    args = parser.parse_args()

    font_med = find_font_file(args.font_medium, MEDIUM_FONT_CANDIDATES, "Medium")
    font_semi = find_font_file(args.font_semibold, SEMIBOLD_FONT_CANDIDATES, "SemiBold")
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    gb_hanzi, gb_punct = collect_gb2312_chars()
    scanned_ui = scan_source_non_ascii_chars()
    curated_body = {ord(c) for c in CURATED_UI_STRINGS if not c.isspace()}
    static_required = scanned_ui | curated_body

    cjk_22_cps = ascii_printable() | gb_hanzi | gb_punct | static_required
    highres_cjk_cps = ascii_printable() | static_required
    num_56_cps = {ord(c) for c in NUM_56_CHARS}
    num_96_cps = {ord(c) for c in NUM_96_CHARS}

    print(f"Medium 字体源:   {font_med}")
    print(f"SemiBold 字体源: {font_semi}")
    print(f"GB2312 汉字/标点: {len(gb_hanzi)} / {len(gb_punct)}")
    print(f"静态 UI 扫描非 ASCII: {len(scanned_ui)}, 静态必选集合: {len(static_required)}")
    print(f"22px 全量兜底: {len(cjk_22_cps)} | 24/30/32/36px 子集: {len(highres_cjk_cps)} | 56/96px 数字: {len(num_56_cps)}/{len(num_96_cps)}")

    if args.dry_run:
        return 0

    base_cmd = resolve_lv_font_conv_cmd()
    jobs = [
        ("font_anyue_cjk_22.c",   font_med,  22, cjk_22_cps,      static_required),
        ("font_anyue_sub_24.c",   font_med,  24, highres_cjk_cps, static_required),
        ("font_anyue_body_30.c",  font_med,  30, highres_cjk_cps, static_required),
        ("font_anyue_label_32.c", font_semi, 32, highres_cjk_cps, static_required),
        ("font_anyue_title_36.c", font_semi, 36, highres_cjk_cps, static_required),
        ("font_anyue_num_56.c",   font_semi, 56, num_56_cps,      num_56_cps),
        ("font_anyue_num_96.c",   font_semi, 96, num_96_cps,      num_96_cps),
    ]

    for fname, fpath, sz, cps, _ in jobs:
        run_lv_font_conv(base_cmd, fpath, sz, cps, OUT_DIR / fname)

    print("\n=== 生成覆盖率与位图规模报告 ===")
    for fname, _, _, req_all, req_must in jobs:
        info = inspect_generated_c(OUT_DIR / fname, req_must)
        print(
            f"{fname:23s} {info['file_bytes']:8d} B 源码, "
            f"{info['bitmap_bytes']:8d} B 位图, "
            f"码点 {info['covered_count']} / {len(req_all)}"
        )
        missing = info["missing"]
        assert isinstance(missing, list)
        if missing:
            chars = "".join(chr(c) for c in missing)
            print(f"错误: {fname} 缺失必选字符: {chars}", file=sys.stderr)
            return 1

    print("校验通过：所有 22/24/30/32/36/56/96 px 字体静态 UI 字符覆盖率 100%。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
