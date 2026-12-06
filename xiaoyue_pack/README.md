> **历史归档文档**：文中角色名称、功能与实现可能已过时。当前产品与代码以根目录 `README.md` 为准；角色统一为**笑虾虾**。

# 小悦 · 像素机器人资源包

环境感知设备的微型机器人「小悦」。针对 **480×480** 屏幕设计:
**48×48 逻辑像素**,设备上每个像素放大 **10×10**(整数倍,最干净)。

## 目录
- `frames_native_48/`  48×48 透明底原始帧(给程序用,按最近邻放大)
- `frames_x10_480/`    480×480 透明底放大帧(直接显示/预览)
- `spritesheet_native_48.png` + `spritesheet.json`  精灵表(8 列,每格 48×48)与动画时序
- `spritesheet_x10.png`  精灵表放大预览
- `gif/`  idle / blink / walk / scan / happy / curious / surprised / sleepy / wake-up / low-battery / found / route / done 共 13 组动画;`scan_radar.gif`、`walk_patrol.gif` 带场景
- `scenes/`  背景(bg_*,不含机器人)与合成预览(preview_*);default 浅色待机 / patrol 巡检室 / radar 夜间雷达
- `xiaoyue_generate.py`  生成脚本(Pillow),改配色或形状后重新运行即可

## 帧与动画(时长单位 ms)
| 动画 | 帧 | 时长 | 说明 |
|---|---|---|---|
| idle | ready_0/1 交替,穿插 blink | 700 / 眨眼 90-110 | 待机呼吸 + 眨眼 |
| blink | ready_0 → blink_0/1/2 | 1500 / 90 / 110 / 90 | 单独眨眼 |
| walk | walk_0..3 | 150 | 原地踏步,身体左右倾 + 摆臂,可在程序里平移 |
| scan | scan_0..7 | 120 | 眼睛左右扫视 + 天线信号环 + 天线闪烁 |
| happy | happy_0..3 | 300 | 开心:大高光眼 + 弧形笑嘴 + 爱心上飘 + 双臂微抬 |
| curious | curious_0..3 | 350 | 好奇:一大一小的眼睛左右张望 + 问号上下浮动 |
| surprised | surprised_0..3 | 150/200/200/600 | 惊讶:白色大眼小瞳孔 + 张嘴 + 跳起(脚离地、影子变小) + 放射线和汗滴 |
| sleepy | sleepy_0..3 | 500 | 困倦:半睁眼 → 闭眼点头 + zZ,天线熄暗、胸灯变暗蓝 |
| wake-up | wake-up_0..5 | 400/250/250/500/250/600 | 醒来:闭眼 → 睁眼打哈欠 → 举手伸懒腰(^ ^) → 放下 → 亮晶晶,天线重新点亮(接 idle) |
| low-battery | low-battery_0..3 | 400 | 低电量:眼角下垂 + 嘴角下撇 + 身体下沉 + 红色电池图标和胸灯闪烁 |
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
