#!/usr/bin/env python3
"""「悦先行」开机 / 关机画面生成器 (480×480, 25fps)
用法: python3 logo_anim.py <logo图片> [输出目录]
- 开机: 黑屏淡入底色 → 红色弧线扫出 → 悦/先/行 依次上浮清晰 → 一道高光掠过 → 定格
- 关机: 定格 → 行/先/悦 依次下沉虚化隐去 → 红色弧线收回 → 底色渐黑(熄屏)
主题: light(白底黑字) / dark(深蓝底白字,高光取小悦的薄荷绿)
"""
import os, sys, math, shutil, subprocess
import numpy as np
from PIL import Image, ImageFilter

W = H = 480
FPS = 25
LOGO_W = 392                 # logo 在屏幕上的宽度(约 82%)
CENTER_Y = 236               # 垂直中心略偏上,视觉更稳

SRC = sys.argv[1] if len(sys.argv) > 1 else '/mnt/user-data/uploads/Unknown.jpeg'
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logo_anim_pack')

THEMES = {
    'light': dict(bg=(255, 255, 255), text=(17, 17, 17), text_glint=(120, 120, 120), red_glint=(255, 170, 170), strength=0.9),
    'dark':  dict(bg=(11, 22, 32), text=(240, 245, 250), text_glint=(124, 255, 214), red_glint=(255, 190, 170), strength=0.95),
}


def ease_out(t):
    t = min(max(t, 0.0), 1.0)
    return 1 - (1 - t) ** 3


def ease_io(t):
    t = min(max(t, 0.0), 1.0)
    return t * t * (3 - 2 * t)


def seg(t, a, b):
    """t 在 [a,b] 内的归一化进度"""
    return min(max((t - a) / (b - a), 0.0), 1.0)


# ------------------------------------------------------------ 抽取 logo 图层
def extract_layers():
    rgb = np.array(Image.open(SRC).convert('RGB')).astype(float)
    mn = rgb.min(axis=2)
    alpha = np.clip((255 - mn - 28) / (215 - 28), 0, 1)          # 去 JPEG 噪点 + 还原抗锯齿
    redness = rgb[..., 0] - (rgb[..., 1] + rgb[..., 2]) / 2
    strong = (redness > 90) & (alpha > 0.9)
    red_col = tuple(int(v) for v in np.median(rgb[strong], axis=0))
    # 红色弧线掩码(膨胀 2px 以带上边缘抗锯齿)
    red_m = Image.fromarray(((redness > 60) & (alpha > 0.05)).astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(5))
    red_m = np.array(red_m) > 0
    sw_a = alpha * red_m
    tx_a = alpha * (~red_m)
    # 文字分成三个字:按列投影找大间隙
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


def to_canvas(a):
    """原图 alpha(float 0-1) → 480x480 画布上的 L 图像"""
    im = Image.fromarray((a * 255).astype(np.uint8))
    s = LOGO_W / im.width
    im = im.resize((LOGO_W, round(im.height * s)), Image.LANCZOS)
    cv = Image.new('L', (W, H), 0)
    cv.paste(im, ((W - LOGO_W) // 2, CENTER_Y - im.height // 2))
    return cv


# ------------------------------------------------------------ 渲染
class Logo:
    def __init__(self):
        sw_a, tx_a, groups, self.red = extract_layers()
        self.swoosh = to_canvas(sw_a)
        self.chars = []
        for (x0, x1) in groups:
            m = np.zeros_like(tx_a)
            m[:, max(x0 - 6, 0):x1 + 7] = 1
            self.chars.append(to_canvas(tx_a * m))
        # 弧线擦除/扫出的方向场(左下 → 右上)
        ys, xs = np.mgrid[0:H, 0:W].astype(float)
        self.X, self.Y = xs, ys
        d = np.array([1.0, -0.45]); d /= np.linalg.norm(d)
        self.s = xs * d[0] + ys * d[1]
        sa = np.array(self.swoosh) > 10
        self.smin, self.smax = self.s[sa].min(), self.s[sa].max()
        # 高光带方向
        ang = math.radians(-22)
        self.u = (math.cos(ang), math.sin(ang))
        self.proj = xs * self.u[0] + ys * self.u[1]
        allm = (np.array(self.swoosh) > 10)
        for c in self.chars:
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

    def frame(self, th, bg, chars_state, sw_p, glint_t, black_mix=0.0):
        """chars_state: [(opacity, dy, blur)]*3;  sw_p: 弧线进度0-1;  glint_t: 高光位置0-1或None;
        black_mix: 0=正常底色 1=纯黑"""
        T = THEMES[th]
        bgc = np.array(bg, float) * (1 - black_mix)
        out = np.empty((H, W, 3)); out[:] = bgc
        text_col = np.array(T['text'], float) * (1 - black_mix * 0.0)
        layers = []
        sw_alpha = self.elem_alpha(self.swoosh, 1.0) * self.wipe(sw_p) if sw_p > 0 else None
        if sw_alpha is not None:
            layers.append((sw_alpha, np.array(self.red, float), np.array(T['red_glint'], float)))
        for im, (op, dy, bl) in zip(self.chars, chars_state):
            if op <= 0.003:
                continue
            layers.append((self.elem_alpha(im, op, dy, bl), text_col, np.array(T['text_glint'], float)))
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


def boot_frames(L, th):
    bg = THEMES[th]['bg']
    n = int(4.0 * FPS)
    starts = [0.55, 0.75, 0.95]
    frames = []
    for i in range(n):
        t = i / FPS
        k = 1 - ease_out(seg(t, 0.0, 0.25))                 # 黑 → 底色
        cs = []
        for st in starts:
            p = ease_out(seg(t, st, st + 0.6))
            cs.append((p, (1 - p) * 16, (1 - p) * 5))        # 上浮 16px,由虚到实
        sw = ease_out(seg(t, 0.25, 1.05))
        g = seg(t, 1.7, 2.45)
        frames.append(L.frame(th, bg, cs, sw, g if 0 < g < 1 else None, black_mix=k))
    return frames


def shutdown_frames(L, th):
    bg = THEMES[th]['bg']
    n = int(3.6 * FPS)
    starts = [0.75, 0.55, 0.35]                              # 悦 先 行 的开始时间(行最先走)
    frames = []
    for i in range(n):
        t = i / FPS
        cs = []
        for st in starts:
            p = ease_io(seg(t, st, st + 1.0))
            cs.append((1 - p, p * 9, p * 4.5))               # 下沉 9px,渐虚
        sw = 1 - ease_io(seg(t, 1.3, 2.2))
        k = ease_io(seg(t, 2.2, 2.9))                        # 底色 → 黑(熄屏)
        frames.append(L.frame(th, bg, cs, sw, None, black_mix=k))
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
    # 透明底 logo 图层(给其它场景复用)
    layers_dir = os.path.join(OUT, 'logo_layers'); os.makedirs(layers_dir)
    for th in THEMES:
        T = THEMES[th]
        sw = np.asarray(L.swoosh)
        tx = np.zeros((H, W))
        for c in L.chars:
            tx = np.maximum(tx, np.asarray(c, float))
        rgba = np.zeros((H, W, 4), np.uint8)
        a_all = np.maximum(sw.astype(float), tx)
        rgba[..., :3] = np.where((sw > 10)[..., None], np.array(L.red, np.uint8), np.array(T['text'], np.uint8))
        rgba[..., 3] = a_all.astype(np.uint8)
        Image.fromarray(rgba, 'RGBA').save(os.path.join(layers_dir, f'logo_{th}_transparent_480.png'))
    for th in THEMES:
        for kind, fn in (('boot', boot_frames), ('shutdown', shutdown_frames)):
            frames = fn(L, th)
            d = os.path.join(OUT, f'{kind}_{th}_frames'); os.makedirs(d)
            for i, f in enumerate(frames):
                f.save(os.path.join(d, f'{i:04d}.png'))
            save_gif(os.path.join(OUT, f'{kind}_{th}.gif'), frames)
            save_mp4(d, os.path.join(OUT, f'{kind}_{th}.mp4'))
            print(kind, th, len(frames), 'frames')
        # 定格静态图
        L.frame(th, THEMES[th]['bg'], [(1, 0, 0)] * 3, 1.0, None).save(os.path.join(OUT, f'logo_static_{th}.png'))
    with open(os.path.join(OUT, 'README.md'), 'w', encoding='utf-8') as fh:
        fh.write(README)
    shutil.copy(os.path.abspath(__file__), os.path.join(OUT, 'logo_anim.py'))


README = """# 「悦先行」开机 / 关机画面

480×480,25fps。每套都有 白底(light)和深色(dark)两个版本。

## 文件
- `boot_*.mp4 / .gif`        开机动画,4.0 s(100 帧)
- `shutdown_*.mp4 / .gif`    关机动画,3.6 s(90 帧)
- `boot_*_frames/`、`shutdown_*_frames/`   逐帧 PNG(0000.png 起),设备端按 25fps 顺序播放即可
- `logo_static_*.png`        定格静态图(开机结束帧,可作启动页/待机封面)
- `logo_layers/`             透明底 logo,可叠到任意背景上
- `logo_anim.py`             生成脚本(需要 Pillow、numpy、ffmpeg),改时间/配色后重跑即可

## 时间线
开机: 0–0.25s 黑屏淡入底色 → 0.25–1.05s 红色弧线从左下扫向右上 → 0.55–1.55s 「悦」「先」「行」依次上浮并由虚变实(各间隔 0.2s) → 1.7–2.45s 一道高光掠过 → 定格到 4.0s
关机: 0–0.35s 定格 → 0.35–1.95s 「行」「先」「悦」依次下沉虚化隐去(各间隔 0.2s,每个 1.0s) → 1.3–2.2s 红色弧线从右上收回 → 2.2–2.9s 底色渐黑(熄屏) → 黑屏到 3.6s
注意:关机最后一帧是纯黑,和屏幕熄灭衔接;开机第一帧也是纯黑,和上电衔接。

## 配色
light: 背景 #FFFFFF,文字 #111111,红色取自原 logo,高光 文字 #787878 / 弧线 #FFAAAA
dark:  背景 #0B1620,文字 #F0F5FA,红色同原 logo,高光 薄荷绿 #7CFFD6(与小悦的眼睛同色)
"""

if __name__ == '__main__':
    main()
