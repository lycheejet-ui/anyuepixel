#!/usr/bin/env python3
"""小悦 像素机器人 · 资源生成器
运行:  python3 xiaoyue_generate.py   (需要 Pillow)
输出:  ./xiaoyue_pack/  (native=48x48 原始帧, x10=480x480 放大帧, 精灵表, GIF, 场景)
改配色/形状只需改下面的常量和 draw_robot(),重新运行即可。
"""
import os, math, json, shutil
from PIL import Image, ImageDraw

N = 48          # 逻辑像素
SCALE = 10      # 480 / 48
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "xiaoyue_pack")


def H(h, a=255):
    return (int(h[1:3], 16), int(h[3:5], 16), int(h[5:7], 16), a)


O = H('#1B2F40')
WHITE = H('#FFFFFF')
PB = dict(b=H('#A8DCEC'), h=H('#F2FBFF'), s=H('#6FB3CE'))
PD = dict(b=H('#6FB3CE'), h=H('#A8DCEC'), s=H('#4A8AA6'))
PF = dict(b=H('#5A9DB8'), h=H('#8FC9DD'), s=H('#3E7A94'))
PA = dict(b=H('#FFB84D'), h=H('#FFE2A8'), s=H('#E08A1E'))
PAG = dict(b=H('#FFE08A'), h=H('#FFFFFF'), s=H('#FFB84D'))
PBL = dict(b=H('#7CC4FF'), h=H('#C8E6FF'), s=H('#3E86D6'))

STATES = {
    'ready': dict(eye='#6CF5C2', ed='#2FBF92', L='#4ADE80', Ld='#22A55A', arm=(12, 37, 36, 37), shape='round', mouth='smile'),
    'found': dict(eye='#FFC24D', ed='#E08A1E', L='#FFB020', Ld='#D98000', arm=(12, 37, 37.5, 34), shape='wide', mouth='o'),
    'route': dict(eye='#7CC4FF', ed='#3E86D6', L='#4DA3FF', Ld='#2A6FD0', arm=(12, 37, 38.5, 36), shape='flat', mouth='line'),
    'done':  dict(eye='#6CF5C2', ed='#2FBF92', L='#FF7AA2', Ld='#D8446E', arm=(9.5, 34, 38.5, 34), shape='arc', mouth='open'),
    'scan':  dict(eye='#7CC4FF', ed='#3E86D6', L='#4DA3FF', Ld='#2A6FD0', arm=(12, 37, 36, 37), shape='round', mouth='line'),
}

# ---------------------------------------------------------------- 几何工具
def rr(x0, y0, x1, y1, r):
    def f(x, y):
        if x < x0 or x > x1 or y < y0 or y > y1:
            return False
        cx = min(max(x, x0 + r), x1 - r)
        cy = min(max(y, y0 + r), y1 - r)
        return (x - cx) ** 2 + (y - cy) ** 2 <= r * r + 0.01
    return f


def ell(cx, cy, rx, ry):
    return lambda x, y: ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1


def mask(f):
    return {y * N + x for y in range(N) for x in range(N) if f(x + .5, y + .5)}


def g(m, x, y):
    return 0 <= x < N and 0 <= y < N and (y * N + x) in m


def put(L, f, pal):
    """画一个带描边+高光+阴影的部件"""
    m = mask(f)
    for y in range(N):
        for x in range(N):
            i = y * N + x
            if i in m:
                continue
            if g(m, x - 1, y) or g(m, x + 1, y) or g(m, x, y - 1) or g(m, x, y + 1):
                L[i] = O
    for i in m:
        y, x = divmod(i, N)
        c = pal['b']
        if not g(m, x, y + 1) or not g(m, x, y + 2) or not g(m, x + 1, y):
            c = pal['s']
        elif not g(m, x, y - 1) or not g(m, x - 1, y):
            c = pal['h']
        L[i] = c


def fill(L, f, c):
    for y in range(N):
        for x in range(N):
            if f(x + .5, y + .5):
                L[y * N + x] = c


def pts(L, a, c, D):
    for x, y in a:
        L[(y - D) * N + x] = c


def plus(cx, cy, h):
    return lambda x, y: (cx - 1 <= x <= cx + 1 and cy - h <= y <= cy + h) or (cx - h <= x <= cx + h and cy - 1 <= y <= cy + 1)


def to_img(L):
    im = Image.new('RGBA', (N, N))
    im.putdata([p if p is not None else (0, 0, 0, 0) for p in L])
    return im


# ---------------------------------------------------------------- 机器人
def draw_eyes(U, s, D, blink, edx, eye, ed):
    shape = s['shape']
    for cx in (18 + edx, 30 + edx):
        cy = 21 - D
        if shape == 'arc':
            def d(x, y, cx=cx):
                q = math.hypot(x - cx, y - (23 - D))
                return 2.4 <= q <= 4.4 and y <= 23 - D
            fill(U, d, eye)
            continue
        if blink == 2:
            fill(U, lambda x, y, cx=cx, cy=cy: cx - 3 <= x <= cx + 3 and cy + .5 <= y <= cy + 2.5, eye)
            continue
        if blink == 1:
            fill(U, ell(cx, cy + 1.4, 3, 2.2), eye)
            continue
        if shape == 'wide':
            e = ell(cx, cy, 3.6, 5.2)
        elif shape == 'flat':
            e0 = ell(cx, cy + 1, 3.4, 4)
            e = lambda x, y, e0=e0, cy=cy: e0(x, y) and y >= cy - 1.2
        else:
            e = ell(cx, cy, 3, 4.4)
        fill(U, e, eye)
        fill(U, lambda x, y, e=e, cy=cy: e(x, y) and y > cy + 1.6, ed)
        if shape != 'flat':
            fill(U, lambda x, y, cx=cx, cy=cy: cx - 2 <= x <= cx and cy - 3.5 <= y <= cy - 1.5, WHITE)
        fill(U, lambda x, y, cx=cx, cy=cy: cx + 1 <= x <= cx + 2 and cy + 1.5 <= y <= cy + 2.5, WHITE)


def draw_mouth(U, s, D, eye):
    m = s['mouth']
    pink = H('#FF9DB8')
    if m == 'smile':
        pts(U, [(21, 25), (26, 25), (22, 26), (23, 26), (24, 26), (25, 26)], eye, D)
    elif m == 'o':
        fill(U, ell(24, 26.5 - D, 1.3, 1.8), pink)
    elif m == 'line':
        pts(U, [(22, 26), (23, 26), (24, 26), (25, 26)], eye, D)
    elif m == 'open':
        mm = ell(24, 24.5 - D, 3.2, 3.4)
        fill(U, lambda x, y: mm(x, y) and y >= 24.5 - D, pink)
        t = ell(24, 27.5 - D, 1.8, 1.4)
        fill(U, lambda x, y: t(x, y) and y >= 26.5 - D, H('#E5607F'))


def draw_robot(name, D=0, X=0, blink=0, edx=0, lift=(0, 0), arm=None, spark=0, ring=None, glow=False):
    """返回 48x48 透明底 RGBA。
    D=身体上浮像素, X=整体横移, blink=0/1/2(睁/半闭/闭), edx=眼睛横移,
    lift=(左脚,右脚)抬起像素, arm=(lx,ly,rx,ry), spark=星星大小切换, ring=(半径,透明度)雷达环, glow=天线发亮"""
    s = STATES[name]
    eye, ed, Lc, Ld = H(s['eye']), H(s['ed']), H(s['L']), H(s['Ld'])
    arm = arm or s['arm']
    out = [None] * (N * N)
    fill(out, ell(24, 45.5, 13, 1.4), (0, 0, 0, 48))          # 地面影子

    F = [None] * (N * N)                                       # 脚
    for x0, lf in ((15, lift[0]), (25, lift[1])):
        put(F, rr(x0, 42 - lf, x0 + 8, 46 - lf, 2), PF)

    U = [None] * (N * N)                                       # 上半身
    put(U, rr(23, 6 - D, 25, 11 - D, 0), PD)                   # 天线杆
    put(U, ell(24, 5 - D, 3.2, 3.2), PAG if glow else PA)      # 天线球
    put(U, rr(3, 16 - D, 9, 28 - D, 3), PD)                    # 耳机
    put(U, rr(39, 16 - D, 45, 28 - D, 3), PD)
    fill(U, lambda x, y: 5 <= x <= 7 and 21 - D <= y <= 23 - D, Lc)
    fill(U, lambda x, y: 41 <= x <= 43 and 21 - D <= y <= 23 - D, Lc)
    put(U, rr(14, 31 - D, 34, 44 - D, 5), PB)                  # 身体
    put(U, ell(24, 38 - D, 2.2, 2.2), dict(b=Lc, h=WHITE, s=Ld))  # 胸口状态灯
    put(U, ell(arm[0], arm[1] - D, 2.6, 4.2), PB)              # 手臂
    put(U, ell(arm[2], arm[3] - D, 2.6, 4.2), PB)
    put(U, rr(7, 9 - D, 41, 33 - D, 8), PB)                    # 头
    fill(U, lambda x, y: 12 <= x <= 15 and 10 <= y <= 11, WHITE)   # 头顶高光
    fill(U, rr(11, 13 - D, 37, 29 - D, 5), H('#2A4A62'))       # 屏幕边
    fill(U, rr(12, 14 - D, 36, 28 - D, 4), H('#12283A'))       # 屏幕
    fill(U, ell(14.5, 26 - D, 2.4, 1.4), H('#FF9DB8'))         # 腮红
    fill(U, ell(33.5, 26 - D, 2.4, 1.4), H('#FF9DB8'))
    draw_eyes(U, s, D, blink, edx, eye, ed)
    draw_mouth(U, s, D, eye)

    for i, p in enumerate(F):
        if p is not None:
            out[i] = p
    for i, p in enumerate(U):
        if p is not None:
            y, x = divmod(i, N)
            if 0 <= x + X < N:
                out[y * N + x + X] = p

    # 状态特效
    if name == 'found':
        put(out, rr(40, 3, 42, 8, 0), PA)
        put(out, rr(40, 9, 42, 11, 0), PA)
    elif name == 'route':
        put(out, rr(37, 8, 39, 10, 0), PBL)
        put(out, rr(40, 5, 42, 7, 0), PBL)
        put(out, rr(43, 2, 46, 5, 0), PBL)
    elif name == 'done':
        put(out, plus(40, 6, 3 if spark == 0 else 2), PA)
        put(out, plus(8, 6, 2 if spark == 0 else 3), PA)
        put(out, rr(44, 10, 46, 12, 0), PA)
    if ring is not None:
        r, a = ring
        for y in range(N):
            for x in range(N):
                dx, dy = x + .5 - 24, y + .5 - (5 - D)
                d = math.hypot(dx, dy)
                if abs(d - r) <= 0.75 and abs(dy) <= d * 0.45 and abs(dx) >= r * 0.5 and out[y * N + x] is None:
                    out[y * N + x] = (124, 196, 255, a)
    return to_img(out)


# ---------------------------------------------------------------- 帧与动画
def build_frames():
    fr = {}
    for D in (0, 1):
        fr[f'ready_{D}'] = draw_robot('ready', D=D)
        fr[f'found_{D}'] = draw_robot('found', D=D)
        fr[f'route_{D}'] = draw_robot('route', D=D)
        fr[f'done_{D}'] = draw_robot('done', D=D, spark=D)
    for i, b in enumerate((1, 2, 1)):
        fr[f'blink_{i}'] = draw_robot('ready', blink=b)
    walk = [dict(D=0, X=-1, lift=(0, 1), arm=(12, 35, 36, 39)),
            dict(D=1, X=0, lift=(0, 0)),
            dict(D=0, X=1, lift=(1, 0), arm=(12, 39, 36, 35)),
            dict(D=1, X=0, lift=(0, 0))]
    for i, kw in enumerate(walk):
        fr[f'walk_{i}'] = draw_robot('ready', **kw)
    edx = [-2, -2, -1, 0, 2, 2, 1, 0]
    for f in range(8):
        fr[f'scan_{f}'] = draw_robot('scan', D=(f // 2) % 2, edx=edx[f],
                                      ring=(5 + (f % 4) * 3, 255 - (f % 4) * 45), glow=(f % 2 == 0))
    return fr


ANIMS = {
    'idle':  [('ready_0', 700), ('ready_1', 700), ('ready_0', 700), ('ready_1', 700), ('ready_0', 700),
              ('blink_0', 90), ('blink_1', 110), ('blink_2', 90)],
    'blink': [('ready_0', 1500), ('blink_0', 90), ('blink_1', 110), ('blink_2', 90)],
    'walk':  [(f'walk_{i}', 150) for i in range(4)],
    'scan':  [(f'scan_{i}', 120) for i in range(8)],
    'found': [('found_0', 600), ('found_1', 600)],
    'route': [('route_0', 600), ('route_1', 600)],
    'done':  [('done_0', 600), ('done_1', 600)],
}
SHEET_ORDER = (['ready_0', 'ready_1', 'blink_0', 'blink_1', 'blink_2', 'found_0', 'found_1', 'route_0', 'route_1',
                'done_0', 'done_1'] + [f'walk_{i}' for i in range(4)] + [f'scan_{i}' for i in range(8)])


# ---------------------------------------------------------------- 场景
def draw_pattern(d, x, y, rows, colors):
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            if ch in colors:
                d.point((x + i, y + j), fill=colors[ch])


def bg_default():
    im = Image.new('RGBA', (N, N), H('#DCEBF2'))
    ImageDraw.Draw(im).rectangle((0, 44, N - 1, N - 1), fill=H('#C3D6E0'))
    return im


def bg_patrol(phase=0):
    im = Image.new('RGBA', (N, N), H('#E6F0F5'))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 30, N - 1, N - 1), fill=H('#C9DCE6'))
    d.line((0, 30, N - 1, 30), fill=H('#9DB6C6'))
    for y in (34, 39, 45):
        d.line((0, y, N - 1, y), fill=H('#B5CBD8'))
    for x in range(-36, 90, 12):
        d.line((24, 30, x, N - 1), fill=H('#B5CBD8'))
    amber, dark = H('#FFB84D'), O
    for x in range(N):                                # 巡检路线(底部虚线,随帧滚动)
        if (x + phase) % 4 < 2:
            d.point((x, 47), fill=amber)
    for fx in (5, 42):                                # 路点小旗
        d.line((fx, 33, fx, 40), fill=dark)
        d.rectangle((fx + 1, 33, fx + 3, 35), fill=amber)
        d.line((fx + 1, 36, fx + 3, 36), fill=H('#E08A1E'))
        for y in range(41, 47, 2):
            d.point((fx, y), fill=amber)
    draw_pattern(d, 0, 2, [".OOO.", ".ORO.", ".ORO.", ".ORO.", "ORRRO", "ORRRO", ".OOO."],
                 {'O': dark, 'R': H('#FF6B6B')})          # 温度计
    draw_pattern(d, 0, 11, ["..B..", ".BBB.", "BWBBB", "BBBBB", "BBBBB", ".BBB."],
                 {'B': H('#4DA3FF'), 'W': WHITE, 'D': dark})         # 湿度水滴
    return im


def bg_radar(angle=0.0, blips=((5, 6), (41, 6), (4, 42), (43, 41))):
    bg, acc = (14, 31, 46), (47, 191, 146)
    im = Image.new('RGBA', (N, N), bg + (255,))
    px = im.load()
    for y in range(N):
        for x in range(N):
            dx, dy = x + .5 - 24, y + .5 - 24
            d = math.hypot(dx, dy)
            c = bg
            if any(abs(d - r) < 0.55 for r in (8, 14, 20, 26, 32)):
                c = (29, 74, 96)
            elif (x in (23, 24) and y % 2 == 0) or (y in (23, 24) and x % 2 == 0):
                c = (23, 58, 77)
            if d <= 36:
                diff = (angle - math.degrees(math.atan2(dy, dx))) % 360
                if diff < 50:
                    t = (1 - diff / 50) * 0.55
                    c = tuple(int(c[i] + (acc[i] - c[i]) * t) for i in range(3))
                if diff < 3:
                    c = (108, 245, 194)
            px[x, y] = c + (255,)
    for bx, by in blips:                                 # 目标亮点:扫描线刚扫过时更亮
        diff = (angle - math.degrees(math.atan2(by - 24, bx - 24))) % 360
        if diff < 110:
            col = (108, 245, 194) if diff < 50 else (47, 191, 146)
            ImageDraw.Draw(im).rectangle((bx, by, bx + 1, by + 1), fill=col + (255,))
    return im


def compose(bg, robot):
    im = bg.copy()
    im.alpha_composite(robot)
    return im


def up(im):
    return im.resize((N * SCALE, N * SCALE), Image.NEAREST)


def save_gif(path, frames, durations):
    rgb = [up(f).convert('RGB') for f in frames]
    rgb[0].save(path, save_all=True, append_images=rgb[1:], duration=durations, loop=0, disposal=2, optimize=False)


# ---------------------------------------------------------------- 主流程
def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    for sub in ('frames_native_48', 'frames_x10_480', 'gif', 'scenes'):
        os.makedirs(os.path.join(OUT, sub))
    fr = build_frames()

    for name, im in fr.items():
        im.save(os.path.join(OUT, 'frames_native_48', name + '.png'))
        up(im).save(os.path.join(OUT, 'frames_x10_480', name + '.png'))

    cols = 8
    rows = math.ceil(len(SHEET_ORDER) / cols)
    sheet = Image.new('RGBA', (cols * N, rows * N), (0, 0, 0, 0))
    meta = {'cell': N, 'scale_for_480_screen': SCALE, 'columns': cols, 'frames': {}, 'animations': {}}
    for i, name in enumerate(SHEET_ORDER):
        x, y = (i % cols) * N, (i // cols) * N
        sheet.paste(fr[name], (x, y))
        meta['frames'][name] = dict(x=x, y=y, w=N, h=N)
    for a, seq in ANIMS.items():
        meta['animations'][a] = [dict(frame=f, ms=ms) for f, ms in seq]
    sheet.save(os.path.join(OUT, 'spritesheet_native_48.png'))
    up(sheet).save(os.path.join(OUT, 'spritesheet_x10.png'))
    with open(os.path.join(OUT, 'spritesheet.json'), 'w', encoding='utf-8') as fh:
        json.dump(meta, fh, ensure_ascii=False, indent=2)

    base = bg_default()
    for a, seq in ANIMS.items():
        if a == 'scan':
            continue
        save_gif(os.path.join(OUT, 'gif', a + '.gif'), [compose(base, fr[f]) for f, _ in seq], [ms for _, ms in seq])
    scan_frames = [compose(bg_radar(angle=f * 45 + 20), fr[f'scan_{f}']) for f in range(8)]
    save_gif(os.path.join(OUT, 'gif', 'scan_radar.gif'), scan_frames, [120] * 8)
    walk_frames = [compose(bg_patrol(phase=i), fr[f'walk_{i}']) for i in range(4)]
    save_gif(os.path.join(OUT, 'gif', 'walk_patrol.gif'), walk_frames, [150] * 4)

    sc = os.path.join(OUT, 'scenes')
    for nm, bg in (('default', bg_default()), ('patrol', bg_patrol()), ('radar', bg_radar(angle=60))):
        bg.save(os.path.join(sc, f'bg_{nm}_native_48.png'))
        up(bg).save(os.path.join(sc, f'bg_{nm}_x10.png'))
    up(compose(bg_default(), fr['ready_0'])).save(os.path.join(sc, 'preview_default_ready.png'))
    up(compose(bg_patrol(), fr['ready_0'])).save(os.path.join(sc, 'preview_patrol_ready.png'))
    up(compose(bg_patrol(), fr['found_0'])).save(os.path.join(sc, 'preview_patrol_found.png'))
    up(compose(bg_radar(angle=65), fr['scan_2'])).save(os.path.join(sc, 'preview_radar_scan.png'))
    up(compose(bg_default(), fr['done_0'])).save(os.path.join(sc, 'preview_default_done.png'))

    write_readme()
    shutil.copy(os.path.abspath(__file__), os.path.join(OUT, 'xiaoyue_generate.py'))
    print('done ->', OUT)


README = """# 小悦 · 像素机器人资源包

环境感知设备的微型机器人「小悦」。针对 **480×480** 屏幕设计:
**48×48 逻辑像素**,设备上每个像素放大 **10×10**(整数倍,最干净)。

## 目录
- `frames_native_48/`  48×48 透明底原始帧(给程序用,按最近邻放大)
- `frames_x10_480/`    480×480 透明底放大帧(直接显示/预览)
- `spritesheet_native_48.png` + `spritesheet.json`  精灵表(8 列,每格 48×48)与动画时序
- `spritesheet_x10.png`  精灵表放大预览
- `gif/`  idle / blink / walk / scan / found / route / done 动画;`scan_radar.gif`、`walk_patrol.gif` 带场景
- `scenes/`  背景(bg_*,不含机器人)与合成预览(preview_*);default 浅色待机 / patrol 巡检室 / radar 夜间雷达
- `xiaoyue_generate.py`  生成脚本(Pillow),改配色或形状后重新运行即可

## 帧与动画(时长单位 ms)
| 动画 | 帧 | 时长 | 说明 |
|---|---|---|---|
| idle | ready_0/1 交替,穿插 blink | 700 / 眨眼 90-110 | 待机呼吸 + 眨眼 |
| blink | ready_0 → blink_0/1/2 | 1500 / 90 / 110 / 90 | 单独眨眼 |
| walk | walk_0..3 | 150 | 原地踏步,身体左右倾 + 摆臂,可在程序里平移 |
| scan | scan_0..7 | 120 | 眼睛左右扫视 + 天线信号环 + 天线闪烁 |
| found | found_0/1 | 600 | 发现新目标:琥珀色大眼 + 感叹号 |
| route | route_0/1 | 600 | 航线规划完成:专注眼 + 路径点 |
| done | done_0/1 | 600 | 任务完成:笑眼 + 星星闪烁 |

## 口头禅 ↔ 动画
- 「巡检任务准备就绪!」 → idle(绿灯)
- 「发现新目标!」 → found(橙灯)
- 「航线规划完成!」 → route(蓝灯)
- 「任务完成,干得漂亮!」 → done(粉灯)
- 巡检/感知过程中 → scan 或 walk

## 配色
外壳 #A8DCEC / #F2FBFF(高光) / #6FB3CE(阴影) · 描边 #1B2F40 · 屏幕 #12283A
天线 #FFB84D · 腮红 #FF9DB8 · 眼睛 #6CF5C2(绿)/#FFC24D(琥珀)/#7CC4FF(蓝)
胸灯:待命 #4ADE80 · 告警 #FFB020 · 导航 #4DA3FF · 完成 #FF7AA2

## 集成提示
- **一定用最近邻缩放(关闭抗锯齿/双线性)**。Android: `Paint.isFilterBitmap = false`;Web: `image-rendering: pixelated`;Pygame: `transform.scale`(非 smoothscale)。
- 精灵图是透明底,场景背景另外分层,方便换场景。
- 机器人占满了 48×48 的大部分区域,背景细节主要出现在四角和脚下。
"""


def write_readme():
    with open(os.path.join(OUT, 'README.md'), 'w', encoding='utf-8') as fh:
        fh.write(README)


if __name__ == '__main__':
    main()
