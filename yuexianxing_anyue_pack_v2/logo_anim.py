#!/usr/bin/env python3
"""「悦先行 + 广州安粤」开机 / 关机画面生成器 (480×480, 25fps)  —— v2
用法: python3 logo_anim.py <logo图片> [输出目录]
改公司名/字号/间距: 改下面的 NAME / NAME_SIZE / NAME_GAP / GAP_LOGO_NAME。
中文字体: 默认找 Noto Sans CJK SC Bold;也可 export XIAOYUE_FONT=/path/to/font.ttc 指定。

- 开机: 黑屏淡入底色 → 红色弧线扫出 → 悦/先/行 依次上浮 → 「广州安粤」四字依次浮现 → 一道高光掠过(logo+名字) → 定格
- 关机: 定格 → 「粤安州广」从后往前隐去 → 行/先/悦 依次下沉虚化 → 红色弧线收回 → 底色渐黑(熄屏)
主题: light(白底黑字) / dark(深蓝底白字,高光取小悦的薄荷绿)
"""
import os, sys, math, shutil, subprocess
import numpy as np
from PIL import Image, ImageFilter, ImageDraw, ImageFont

W = H = 480
FPS = 25
LOGO_W = 392                 # logo 原图宽度缩放到此(与 v1 一致,内容约占屏宽 78%)
NAME = '广州安粤'
NAME_SIZE = 44               # 公司名字号(px)
NAME_GAP = 28                # 字与字之间的空隙(px)
GAP_LOGO_NAME = 34           # logo 底边到公司名顶边(px)
OPTICAL_SHIFT = -6           # 整体视觉上略偏上

SRC = sys.argv[1] if len(sys.argv) > 1 else '/mnt/user-data/uploads/Unknown.jpeg'
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logo_anim_pack')

THEMES = {
    'light': dict(bg=(255, 255, 255), text=(17, 17, 17), name=(51, 51, 51), text_glint=(120, 120, 120), red_glint=(255, 170, 170), strength=0.9),
    'dark':  dict(bg=(11, 22, 32), text=(240, 245, 250), name=(196, 208, 219), text_glint=(124, 255, 214), red_glint=(255, 190, 170), strength=0.95),
}


def ease_out(t):
    t = min(max(t, 0.0), 1.0)
    return 1 - (1 - t) ** 3


def ease_io(t):
    t = min(max(t, 0.0), 1.0)
    return t * t * (3 - 2 * t)


def seg(t, a, b):
    return min(max((t - a) / (b - a), 0.0), 1.0)


def load_font(size):
    cands = [os.environ.get('XIAOYUE_FONT', ''),
             '/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc',
             '/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc',
             '/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc',
             'C:/Windows/Fonts/msyhbd.ttc', '/System/Library/Fonts/PingFang.ttc']
    for path in cands:
        if not path or not os.path.exists(path):
            continue
        for idx in range(8):
            try:
                f = ImageFont.truetype(path, size, index=idx)
            except Exception:
                break
            fam = f.getname()[0]
            if 'SC' in fam or 'Zen Hei' in fam or 'YaHei' in fam or 'PingFang' in fam or idx == 0 and not path.endswith('.ttc'):
                return f
        return ImageFont.truetype(path, size, index=0)
    raise RuntimeError('找不到中文字体,请设置环境变量 XIAOYUE_FONT')


# ------------------------------------------------------------ 抽取 logo 图层
def extract_layers():
    rgb = np.array(Image.open(SRC).convert('RGB')).astype(float)
    mn = rgb.min(axis=2)
    alpha = np.clip((255 - mn - 28) / (215 - 28), 0, 1)
    redness = rgb[..., 0] - (rgb[..., 1] + rgb[..., 2]) / 2
    strong = (redness > 90) & (alpha > 0.9)
    red_col = tuple(int(v) for v in np.median(rgb[strong], axis=0))
    red_m = Image.fromarray(((redness > 60) & (alpha > 0.05)).astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(5))
    red_m = np.array(red_m) > 0
    sw_a = alpha * red_m
    tx_a = alpha * (~red_m)
    col = (tx_a > 0.3).sum(axis=0)
    xs = np.where(col > 0)[0]
    groups, start, prev = [], xs[0], xs[0]
    for x in xs[1:]:
        if x - prev > 22:
            groups.append((start, prev)); start = x
        prev = x
    groups.append((start, prev))
    assert len(groups) == 3, f'字符分段异常: {groups}'
    return sw_a, tx_a, groups, red_col


class Logo:
    def __init__(self):
        sw_a, tx_a, groups, self.red = extract_layers()
        scale = LOGO_W / sw_a.shape[1]
        union = np.maximum(sw_a, tx_a)
        ys, xs = np.where(union > 0.3)
        cy0, cy1, cx0, cx1 = ys.min() * scale, ys.max() * scale, xs.min() * scale, xs.max() * scale
        content_h = cy1 - cy0

        # 公司名:四个字各自一层
        font = load_font(NAME_SIZE)
        boxes = [font.getbbox(ch, anchor='ma') for ch in NAME]
        t_min, b_max = min(b[1] for b in boxes), max(b[3] for b in boxes)
        name_h = b_max - t_min
        total_w = len(NAME) * NAME_SIZE + (len(NAME) - 1) * NAME_GAP

        block_h = content_h + GAP_LOGO_NAME + name_h
        block_top = (H - block_h) / 2 + OPTICAL_SHIFT
        px = W / 2 - (cx0 + cx1) / 2                       # logo 内容水平居中
        py = block_top - cy0                               # logo 内容顶边 = block_top
        name_top = block_top + content_h + GAP_LOGO_NAME

        def to_canvas(a):
            im = Image.fromarray((a * 255).astype(np.uint8))
            im = im.resize((LOGO_W, round(im.height * scale)), Image.LANCZOS)
            cv = Image.new('L', (W, H), 0)
            cv.paste(im, (round(px), round(py)))
            return cv

        self.swoosh = to_canvas(sw_a)
        self.chars = []
        for (x0, x1) in groups:
            m = np.zeros_like(tx_a)
            m[:, max(x0 - 6, 0):x1 + 7] = 1
            self.chars.append(to_canvas(tx_a * m))

        self.name_chars = []
        x_start = (W - total_w) / 2
        for i, ch in enumerate(NAME):
            cv = Image.new('L', (W, H), 0)
            d = ImageDraw.Draw(cv)
            cx = x_start + i * (NAME_SIZE + NAME_GAP) + NAME_SIZE / 2
            d.text((round(cx), round(name_top - t_min)), ch, font=font, fill=255, anchor='ma')
            self.name_chars.append(cv)
        self.layout = dict(content_h=round(content_h), name_h=name_h, block_top=round(block_top),
                           name_top=round(name_top), name_w=total_w)

        ys_, xs_ = np.mgrid[0:H, 0:W].astype(float)
        self.X, self.Y = xs_, ys_
        d = np.array([1.0, -0.45]); d /= np.linalg.norm(d)
        self.s = xs_ * d[0] + ys_ * d[1]
        sa = np.array(self.swoosh) > 10
        self.smin, self.smax = self.s[sa].min(), self.s[sa].max()
        ang = math.radians(-22)
        self.u = (math.cos(ang), math.sin(ang))
        self.proj = xs_ * self.u[0] + ys_ * self.u[1]
        allm = sa.copy()
        for c in self.chars + self.name_chars:
            allm |= np.array(c) > 10
        self.pmin, self.pmax = self.proj[allm].min(), self.proj[allm].max()

    def elem_alpha(self, im, op, dy=0.0, blur=0.0):
        if dy or blur:
            im = im.transform((W, H), Image.AFFINE, (1, 0, 0, 0, 1, -dy), resample=Image.BICUBIC)
            if blur > 0.05:
                im = im.filter(ImageFilter.GaussianBlur(blur))
        return np.asarray(im, dtype=float) / 255 * op

    def wipe(self, p):
        soft = 20.0
        th = self.smin - soft + p * (self.smax - self.smin + 2 * soft)
        return np.clip((th - self.s) / soft, 0, 1)

    def frame(self, th, bg, chars_state, name_state, sw_p, glint_t, black_mix=0.0):
        """chars_state: 3 个 (不透明度, dy, 模糊);name_state: 4 个同样的元组;sw_p: 弧线进度;glint_t: 高光位置或 None;
        black_mix: 0=正常底色 1=纯黑"""
        T = THEMES[th]
        bgc = np.array(bg, float) * (1 - black_mix)
        out = np.empty((H, W, 3)); out[:] = bgc
        layers = []
        if sw_p > 0:
            layers.append((self.elem_alpha(self.swoosh, 1.0) * self.wipe(sw_p), np.array(self.red, float), np.array(T['red_glint'], float)))
        for im, (op, dy, bl) in zip(self.chars, chars_state):
            if op > 0.003:
                layers.append((self.elem_alpha(im, op, dy, bl), np.array(T['text'], float), np.array(T['text_glint'], float)))
        for im, (op, dy, bl) in zip(self.name_chars, name_state):
            if op > 0.003:
                layers.append((self.elem_alpha(im, op, dy, bl), np.array(T['name'], float), np.array(T['text_glint'], float)))
        band = None
        if glint_t is not None:
            c = self.pmin - 70 + glint_t * (self.pmax - self.pmin + 140)
            band = np.exp(-((self.proj - c) / 38.0) ** 2) * T['strength']
        for a, col, gcol in layers:
            colimg = np.empty((H, W, 3)); colimg[:] = col
            if band is not None:
                colimg = colimg * (1 - band[..., None]) + gcol * band[..., None]
            out = out * (1 - a[..., None]) + colimg * a[..., None]
        return Image.fromarray(np.clip(out + 0.5, 0, 255).astype(np.uint8))

    def lockup_rgba(self, th):
        """透明底的完整 logo+公司名"""
        T = THEMES[th]
        acc_a = np.zeros((H, W)); acc_c = np.zeros((H, W, 3))
        parts = [(np.asarray(self.swoosh, float) / 255, self.red)]
        parts += [(np.asarray(c, float) / 255, T['text']) for c in self.chars]
        parts += [(np.asarray(c, float) / 255, T['name']) for c in self.name_chars]
        for a, col in parts:
            new_a = a + acc_a * (1 - a)
            with np.errstate(invalid='ignore', divide='ignore'):
                acc_c = np.where(new_a[..., None] > 0,
                                 (np.array(col, float) * a[..., None] + acc_c * (acc_a * (1 - a))[..., None]) / new_a[..., None], acc_c)
            acc_a = new_a
        rgba = np.zeros((H, W, 4), np.uint8)
        rgba[..., :3] = np.clip(acc_c, 0, 255).astype(np.uint8)
        rgba[..., 3] = np.clip(acc_a * 255, 0, 255).astype(np.uint8)
        return Image.fromarray(rgba, 'RGBA')


FULL = [(1, 0, 0)] * 3, [(1, 0, 0)] * 4


def boot_frames(L, th):
    bg = THEMES[th]['bg']
    n = int(4.2 * FPS)
    c_starts = [0.55, 0.75, 0.95]
    n_starts = [1.35 + 0.1 * k for k in range(4)]
    frames = []
    for i in range(n):
        t = i / FPS
        k = 1 - ease_out(seg(t, 0.0, 0.25))
        cs = []
        for st in c_starts:
            p = ease_out(seg(t, st, st + 0.6))
            cs.append((p, (1 - p) * 16, (1 - p) * 5))
        ns = []
        for st in n_starts:
            p = ease_out(seg(t, st, st + 0.5))
            ns.append((p, (1 - p) * 10, (1 - p) * 3))
        sw = ease_out(seg(t, 0.25, 1.05))
        g = seg(t, 1.95, 2.8)
        frames.append(L.frame(th, bg, cs, ns, sw, g if 0 < g < 1 else None, black_mix=k))
    return frames


def shutdown_frames(L, th):
    bg = THEMES[th]['bg']
    n = int(3.9 * FPS)
    n_starts = [0.35 + 0.1 * (3 - i) for i in range(4)]       # 「粤」先走,「广」最后
    c_starts = [1.15, 0.95, 0.75]                            # 悦 先 行:行先走
    frames = []
    for i in range(n):
        t = i / FPS
        ns = []
        for st in n_starts:
            p = ease_io(seg(t, st, st + 0.7))
            ns.append((1 - p, p * 7, p * 3))
        cs = []
        for st in c_starts:
            p = ease_io(seg(t, st, st + 1.0))
            cs.append((1 - p, p * 9, p * 4.5))
        sw = 1 - ease_io(seg(t, 1.6, 2.5))
        k = ease_io(seg(t, 2.5, 3.2))
        frames.append(L.frame(th, bg, cs, ns, sw, None, black_mix=k))
    return frames


def save_gif(path, frames):
    pal = [f.convert('P', palette=Image.ADAPTIVE, colors=96, dither=Image.NONE) for f in frames]
    pal[0].save(path, save_all=True, append_images=pal[1:], duration=int(1000 / FPS), loop=0, disposal=1, optimize=False)


def save_mp4(frames_dir, path):
    cmd = ['ffmpeg', '-y', '-loglevel', 'error', '-framerate', str(FPS), '-i', os.path.join(frames_dir, '%04d.png'),
           '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '12', '-preset', 'slow', '-movflags', '+faststart', path]
    if subprocess.run(cmd).returncode != 0:
        cmd[cmd.index('libx264')] = 'mpeg4'
        subprocess.run(cmd[:cmd.index('-crf')] + ['-q:v', '2', path])


def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)
    L = Logo()
    print('layout', L.layout)
    layers_dir = os.path.join(OUT, 'logo_layers'); os.makedirs(layers_dir)
    for th in THEMES:
        L.lockup_rgba(th).save(os.path.join(layers_dir, f'lockup_{th}_transparent_480.png'))
    for th in THEMES:
        for kind, fn in (('boot', boot_frames), ('shutdown', shutdown_frames)):
            frames = fn(L, th)
            d = os.path.join(OUT, f'{kind}_{th}_frames'); os.makedirs(d)
            for i, f in enumerate(frames):
                f.save(os.path.join(d, f'{i:04d}.png'))
            save_gif(os.path.join(OUT, f'{kind}_{th}.gif'), frames)
            save_mp4(d, os.path.join(OUT, f'{kind}_{th}.mp4'))
            print(kind, th, len(frames), 'frames')
        L.frame(th, THEMES[th]['bg'], *FULL, 1.0, None).save(os.path.join(OUT, f'logo_static_{th}.png'))
    with open(os.path.join(OUT, 'README.md'), 'w', encoding='utf-8') as fh:
        fh.write(README)
    shutil.copy(os.path.abspath(__file__), os.path.join(OUT, 'logo_anim.py'))


README = """# 「悦先行」+「广州安粤」开机 / 关机画面 (v2)

480×480,25fps。白底(light)和深色(dark)两个版本。v2 在 v1 基础上,logo 下方加了公司名「广州安粤」。

## 文件
- `boot_*.mp4 / .gif`        开机动画,4.2 s(105 帧)
- `shutdown_*.mp4 / .gif`    关机动画,3.9 s(97 帧)
- `boot_*_frames/`、`shutdown_*_frames/`   逐帧 PNG(0000.png 起),设备端按 25fps 顺序播放
- `logo_static_*.png`        定格静态图(开机结束帧,logo + 公司名)
- `logo_layers/`             透明底的完整 logo+公司名,可叠到任意背景
- `logo_anim.py`             生成脚本(Pillow、numpy、ffmpeg)。公司名、字号、间距都在文件顶部

## 时间线
开机: 0–0.25s 黑屏淡入底色 → 0.25–1.05s 红色弧线从左下扫向右上 → 0.55–1.55s 「悦」「先」「行」依次上浮并由虚变实(间隔 0.2s)
      → 1.35–2.25s 「广」「州」「安」「粤」依次浮现(间隔 0.1s,各 0.5s) → 1.95–2.8s 高光掠过 logo 与公司名 → 定格到 4.2s
关机: 0–0.35s 定格 → 0.35–1.35s 公司名从「粤」到「广」依次隐去 → 0.75–2.15s 「行」「先」「悦」依次下沉虚化隐去
      → 1.6–2.5s 红色弧线从右上收回 → 2.5–3.2s 底色渐黑(熄屏) → 黑屏到 3.9s
开机第一帧、关机最后一帧都是纯黑,和上电/熄屏衔接。

## 版式
logo 与公司名作为一个整体垂直居中(略偏上 6px);公司名 44px 粗黑体、字距 28px,宽度约为 logo 的 70%,与 logo 底边相距 34px。
light: 背景 #FFFFFF,logo 文字 #111111,公司名 #333333;dark: 背景 #0B1620,logo 文字 #F0F5FA,公司名 #C4D0DB;红色取自原 logo。
公司名字体: Noto Sans CJK SC Bold(开源可商用)。如甲方有指定字体,设置环境变量 XIAOYUE_FONT=字体文件路径 后重跑即可。
"""

if __name__ == '__main__':
    main()
