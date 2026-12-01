#!/usr/bin/env python3
"""Host regression guard for LVGL 9.6.0 compressed font RLE thread-safety, large offsets, and UI typography."""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path

PROJ_ROOT = Path(__file__).resolve().parents[2]
FONT_DIR = PROJ_ROOT / "main" / "ui" / "assets" / "fonts"
UI_DIR = PROJ_ROOT / "main" / "ui"

REQUIRED_STRINGS = [
    "中华人民共和国",
    "笑虾虾",
    "广州天气晴朗",
    "字体渲染测试 1234567890",
    "今日日历",
    "等待校时",
    "联网后自动同步",
    "宜忌暂未同步",
    "系统设置",
    "无线网络",
    "屏幕亮度",
    "声音与音量",
    "电池与续航",
    "自动息屏",
    "打开硬件与字体诊断",
]

FONT_FILES = [
    "font_anyue_cjk_22.c",
    "font_anyue_sub_24.c",
    "font_anyue_body_30.c",
    "font_anyue_label_32.c",
    "font_anyue_title_36.c",
    "font_anyue_num_56.c",
    "font_anyue_num_96.c",
]

PRODUCT_UI_FILES = [
    "ui_mascot.c",
    "ui_weather_calendar.c",
    "ui_market.c",
    "ui_voice.c",
    "ui_settings.c",
    "ui_wifi.c",
]


def parse_c_font(text: str):
    bm_m = re.search(r"glyph_bitmap\[\]\s*=\s*\{(.*?)\};", text, re.S)
    assert bm_m is not None
    bitmap = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", bm_m.group(1))]

    dsc_m = re.search(r"glyph_dsc\[\]\s*=\s*\{(.*?)\};", text, re.S)
    assert dsc_m is not None
    dscs = [
        tuple(int(g) for g in m.groups())
        for m in re.finditer(
            r"\{\.bitmap_index\s*=\s*(\d+),\s*\.adv_w\s*=\s*(\d+),\s*\.box_w\s*=\s*(\d+),"
            r"\s*\.box_h\s*=\s*(\d+),\s*\.ofs_x\s*=\s*(-?\d+),\s*\.ofs_y\s*=\s*(-?\d+)\}",
            dsc_m.group(1),
        )
    ]

    ulists = {
        um.group(1): [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", um.group(2))]
        for um in re.finditer(
            r"static const uint16_t (unicode_list_\d+)\[\]\s*=\s*\{(.*?)\};", text, re.S
        )
    }
    cmaps_m = re.search(r"static const lv_font_fmt_txt_cmap_t cmaps\[\]\s*=\s*\{(.*?)\};", text, re.S)
    assert cmaps_m is not None
    cmaps = [
        (int(em.group(1)), int(em.group(2)), int(em.group(3)), em.group(4))
        for em in re.finditer(
            r"\{\s*\.range_start\s*=\s*(\d+),\s*\.range_length\s*=\s*(\d+),"
            r"\s*\.glyph_id_start\s*=\s*(\d+),\s*\.unicode_list\s*=\s*(NULL|unicode_list_\d+)",
            cmaps_m.group(1),
            re.S,
        )
    ]

    tail = text[-2000:]
    bpp = int(re.search(r"\.bpp\s*=\s*(\d+)", tail).group(1))
    fmt = int(re.search(r"\.bitmap_format\s*=\s*(\d+)", tail).group(1))

    def get_gid(cp: int) -> int:
        for rs, rl, gs, ul in cmaps:
            rcp = cp - rs
            if 0 <= rcp < rl:
                if ul == "NULL":
                    return gs + rcp
                arr = ulists[ul]
                if rcp in arr:
                    return gs + arr.index(rcp)
        return 0

    return bitmap, dscs, get_gid, bpp, fmt


def decode_rle(buf: list[int], w: int, h: int, bpp: int, prefilter: bool) -> tuple[list[list[int]], int]:
    def get_bits(bit_pos: int, length: int) -> int:
        mask = (1 << length) - 1
        bp = bit_pos >> 3
        bo = bit_pos & 7
        if bp >= len(buf):
            raise IndexError(f"bit_pos {bit_pos} out of bounds ({len(buf)} bytes)")
        if bo + length >= 8:
            b0 = buf[bp]
            b1 = buf[bp + 1] if bp + 1 < len(buf) else 0
            return (((b0 << 8) + b1) >> (16 - bo - length)) & mask
        return (buf[bp] >> (8 - bo - length)) & mask

    state = 0
    rdp = 0
    prev_v = 0
    count = 0

    def rle_next() -> int:
        nonlocal state, rdp, prev_v, count
        if state == 0:
            ret = get_bits(rdp, bpp)
            if rdp != 0 and prev_v == ret:
                count = 0
                state = 1
            prev_v = ret
            rdp += bpp
            return ret
        if state == 1:
            v = get_bits(rdp, 1)
            count += 1
            rdp += 1
            if v == 1:
                ret = prev_v
                if count == 11:
                    count = get_bits(rdp, 6)
                    rdp += 6
                    if count != 0:
                        state = 2
                    else:
                        ret = get_bits(rdp, bpp)
                        prev_v = ret
                        rdp += bpp
                        state = 0
                return ret
            ret = get_bits(rdp, bpp)
            prev_v = ret
            rdp += bpp
            state = 0
            return ret
        ret = prev_v
        count -= 1
        if count == 0:
            ret = get_bits(rdp, bpp)
            prev_v = ret
            rdp += bpp
            state = 0
        return ret

    rows: list[list[int]] = []
    line1 = [rle_next() for _ in range(w)]
    rows.append([v * 17 for v in line1])
    for _ in range(1, h):
        line2 = [rle_next() for _ in range(w)]
        line1 = [a ^ b for a, b in zip(line2, line1)] if prefilter else line2
        rows.append([v * 17 for v in line1])
    return rows, rdp


def decode_plain_4bpp(buf: list[int], w: int, h: int) -> list[list[int]]:
    rows: list[list[int]] = []
    idx = 0
    shift = 8
    cur = 0
    for _ in range(h):
        row: list[int] = []
        x = 0
        if shift == 4:
            row.append((cur & 0xF) * 17)
            x += 1
            shift = 8
        while x + 1 < w:
            cur = buf[idx]
            idx += 1
            row.append((cur >> 4) * 17)
            row.append((cur & 0xF) * 17)
            x += 2
        if x < w:
            cur = buf[idx]
            idx += 1
            row.append((cur >> 4) * 17)
            shift = 4
        rows.append(row)
    return rows


def check_sdkconfig_guard() -> bool:
    need_large = False
    cjk22_text = (FONT_DIR / "font_anyue_cjk_22.c").read_text(encoding="utf-8")
    bm_m = re.search(r"glyph_bitmap\[\]\s*=\s*\{(.*?)\};", cjk22_text, re.S)
    if bm_m and len(re.findall(r"0x[0-9a-fA-F]+", bm_m.group(1))) >= 1048576:
        need_large = True

    for rel in ("sdkconfig.defaults", "sdkconfig"):
        content = (PROJ_ROOT / rel).read_text(encoding="utf-8")
        has_compressed = re.search(r"^CONFIG_LV_USE_FONT_COMPRESSED=y$", content, re.M) is not None
        m_units = re.search(r"^CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=(\d+)$", content, re.M)
        assert m_units is not None, f"{rel} 缺少 CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT"
        units = int(m_units.group(1))
        if has_compressed:
            assert units == 1, (
                f"{rel}: LVGL 9.6.0 font_fmt_rle 非线程安全，启用压缩字体时 "
                f"CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT 必须为 1（当前为 {units}）"
            )
        has_large = re.search(r"^CONFIG_LV_FONT_FMT_TXT_LARGE=y$", content, re.M) is not None
        if need_large:
            assert has_large, f"{rel}: font_anyue_cjk_22 位图 >1MB，必须开启 CONFIG_LV_FONT_FMT_TXT_LARGE=y"
    return has_large


def check_fonts(large_enabled: bool) -> None:
    max_bidx_limit = 0xFFFFFFFF if large_enabled else 1048576
    for name in FONT_FILES:
        text = (FONT_DIR / name).read_text(encoding="utf-8")
        bitmap, dscs, get_gid, bpp, fmt = parse_c_font(text)
        assert bpp == 4, f"{name}: bpp={bpp} != 4"
        assert fmt in (0, 1, 2), f"{name}: invalid bitmap_format={fmt}"
        prev_idx = 0
        for gid, d in enumerate(dscs):
            bidx = d[0]
            assert bidx < max_bidx_limit, f"{name}: gid {gid} bitmap_index {bidx} >= {max_bidx_limit}"
            assert bidx >= prev_idx, f"{name}: gid {gid} non-monotonic bitmap_index"
            prev_idx = bidx

        if name in (
            "font_anyue_cjk_22.c",
            "font_anyue_sub_24.c",
            "font_anyue_body_30.c",
            "font_anyue_label_32.c",
            "font_anyue_title_36.c",
        ):
            for s in REQUIRED_STRINGS:
                for ch in s:
                    gid = get_gid(ord(ch))
                    assert gid > 0, f"{name}: missing glyph '{ch}' (U+{ord(ch):04X})"
                    bidx, _, w, h, _, _ = dscs[gid]
                    if ch == " ":
                        continue
                    assert w > 0 and h > 0, f"{name}: empty box for '{ch}'"
                    nb = dscs[gid + 1][0] if gid + 1 < len(dscs) else len(bitmap)
                    slice_buf = bitmap[bidx:nb]
                    if fmt == 0:
                        rows = decode_plain_4bpp(slice_buf, w, h)
                    else:
                        rows, rdp = decode_rle(slice_buf, w, h, bpp, fmt == 1)
                        assert (rdp + 7) // 8 <= len(slice_buf), f"{name}: '{ch}' RLE overread"
                    assert sum(sum(r) for r in rows) > 0, f"{name}: '{ch}' decoded all-zero"


def check_ui_typography_floor() -> None:
    forbidden = ("lv_font_montserrat_12", "lv_font_montserrat_14", "lv_font_montserrat_16",
                 "lv_font_montserrat_18", "lv_font_montserrat_20")
    for fn in PRODUCT_UI_FILES:
        src = (UI_DIR / fn).read_text(encoding="utf-8")
        for pat in forbidden:
            assert pat not in src, f"{fn} 不允许使用 <22px 字体 {pat}"


def check_nocompress_equivalence() -> None:
    font_ttf = Path("/Users/JethroLai/Library/Fonts/NotoSansSC-Medium.ttf")
    assert font_ttf.is_file(), f"Missing {font_ttf}"
    test_chars = "笑虾虾今日月等联中华人民共和国"
    ranges = ",".join(f"0x{ord(c):X}" for c in sorted(set(test_chars)))
    with tempfile.TemporaryDirectory() as td:
        out_nc = os.path.join(td, "diag_30_nc.c")
        subprocess.run(
            [
                "npx",
                "--yes",
                "lv_font_conv",
                "--font",
                str(font_ttf),
                "--size",
                "30",
                "--bpp",
                "4",
                "--format",
                "lvgl",
                "--lv-include",
                "lvgl.h",
                "--no-kerning",
                "--no-compress",
                "-r",
                ranges,
                "-o",
                out_nc,
            ],
            check=True,
        )
        p_bm, p_dsc, p_gid, p_bpp, p_fmt = parse_c_font(
            (FONT_DIR / "font_anyue_body_30.c").read_text(encoding="utf-8")
        )
        n_bm, n_dsc, n_gid, _, n_fmt = parse_c_font(Path(out_nc).read_text(encoding="utf-8"))
        assert n_fmt == 0
        for ch in set(test_chars):
            g1 = p_gid(ord(ch))
            b1, _, w1, h1, _, _ = p_dsc[g1]
            nb1 = p_dsc[g1 + 1][0] if g1 + 1 < len(p_dsc) else len(p_bm)
            rle_rows, _ = decode_rle(p_bm[b1:nb1], w1, h1, p_bpp, p_fmt == 1)

            g2 = n_gid(ord(ch))
            b2, _, w2, h2, _, _ = n_dsc[g2]
            nb2 = n_dsc[g2 + 1][0] if g2 + 1 < len(n_dsc) else len(n_bm)
            nc_rows = decode_plain_4bpp(n_bm[b2:nb2], w2, h2)
            assert (w1, h1) == (w2, h2)
            assert rle_rows == nc_rows, f"Pixel mismatch between RLE and --no-compress for '{ch}'"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check-nocompress", action="store_true")
    args = parser.parse_args()
    large = check_sdkconfig_guard()
    check_fonts(large)
    check_ui_typography_floor()
    if args.check_nocompress:
        check_nocompress_equivalence()
    print("test_font_pipeline_guard PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
