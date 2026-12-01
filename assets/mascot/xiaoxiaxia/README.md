# 笑虾虾（Xiao Xia Xia）吉祥物视觉资产与六状态动画包

> 本目录存放 **ANYUE Pixel Buddy** 升级广州本土特色吉祥物「**笑虾虾（Xiao Xia Xia）**」的完整设计资产（1024×1024 RGBA 透明母版、6 组无边框 Sprite Sheet、可编辑矢量工程文件、480×480 AMOLED 设备预览图与动态 GIF）。
> **工程边界说明**：本资产包为独立视觉资产交付，**未修改 ESP32 固件代码**（`ui_pet.c`、`pet_state.c`、`power_manager.c` 等），亦未删除或覆盖原有 `xiaoyue_pack/` Pixel Pet 资源。

---

## 1. 目录结构说明

```text
assets/mascot/xiaoxiaxia/
├── source/
│   ├── original_reference/      # 从原始设计 PDF 提取的无损参考图及第 4/6 页渲染图（只读归档）
│   └── editable/                # 可编辑 SVG 源文件（基础分层 rig、「哈哈~」矢量贴纸、6 套特效、分层复合工程）
├── style_guide/
│   ├── PHASE_A_PDF_ANALYSIS.md  # Phase A：原始 PDF 视觉特征清单与色彩/比例分析报告
│   ├── CHARACTER_STYLE_GUIDE.md # Phase B：统一角色视觉规范（2头身比例、色板、光影、OLED 规范）
│   ├── base_front_1024.png      # 正面标准基础立绘（1024×1024 RGBA）
│   ├── base_3quarter_1024.png   # 3/4 视角标准立绘（1024×1024 RGBA）
│   └── style_guide_sheet.png    # 角色规范视觉展板（正/斜视对照、深色屏边缘校验、色板）
├── static/                      # Phase C：6 张静态主视觉（1024×1024 RGBA 透明背景）
│   ├── happy.png                # 开心（含矢量「哈哈~」贴纸与爱心星芒）
│   ├── curious.png              # 好奇（大小眼 + 挑眉 + 大小双问号）
│   ├── surprised.png            # 惊讶（大白眼缩瞳 + 离地腾空 + 感叹号/放射线/汗滴）
│   ├── sleepy.png               # 困倦（闭眼微垂 + 嘴边泡泡 + Zzz + 月牙）
│   ├── wake-up.png              # 醒来（半睁打哈欠伸懒腰 + 早茶蒸汽 + 晨曦日出光）
│   └── low-battery.png          # 低电量（垂眼泪光 + 塌缩失力 + 1格红电池）
├── animation/                   # Phase D：6 组共 20 帧对齐动画序列（1024×1024 RGBA）
│   ├── happy/        (happy_01.png .. happy_04.png)
│   ├── curious/      (curious_01.png .. curious_03.png)
│   ├── surprised/    (surprised_01.png .. surprised_03.png)
│   ├── sleepy/       (sleepy_01.png .. sleepy_03.png)
│   ├── wake-up/      (wake-up_01.png .. wake-up_04.png)
│   └── low-battery/  (low-battery_01.png .. low-battery_03.png)
├── spritesheets/                # Phase D：6 组水平无边框/无网格/无文字 RGBA Sprite Sheet
│   ├── happy_sheet.png          # 4096×1024 (4 帧)
│   ├── curious_sheet.png        # 3072×1024 (3 帧)
│   ├── surprised_sheet.png      # 3072×1024 (3 帧)
│   ├── sleepy_sheet.png         # 3072×1024 (3 帧)
│   ├── wake-up_sheet.png        # 4096×1024 (4 帧)
│   └── low-battery_sheet.png    # 3072×1024 (3 帧)
├── previews/                    # Phase E：真实设备尺寸验收资源
│   ├── device_480_transparent/  # 6 × 480×480 RGBA 透明底预览
│   ├── device_480_dark_oled/    # 6 × 480×480 深色 AMOLED (#0B162C) 实机效果预览
│   ├── gif/                     # 6 × 480×480 循环动效 GIF 预览
│   ├── showcase_3x2_dark_oled.png  # 3×2 深色 AMOLED 1:1 验收展板 (1440×960)
│   └── showcase_3x2_light.png      # 3×2 浅色对比展板 (1440×960)
└── tools/                       # 可复现 Python + Headless Chrome SVG 抠图/对齐/合成脚本
```

---

## 2. 六状态动画规格表

| 状态 | 帧数 | 单帧尺寸 | Sheet 尺寸 | 推荐帧时长 | 核心动作与情绪设计 | 节奏 |
|---|---:|---|---|---:|---|---|
| `happy` | 4 | `1024×1024` | `4096×1024` | `200 ms` | 大眼高光微笑 → 张口上跳 → `^ ^` 笑眼 + 爱心/星星扩散 → 回落循环；配 **「哈哈~」** 矢量贴纸 | 活泼 |
| `curious` | 3 | `1024×1024` | `3072×1024` | `340 ms` | 一大一小好奇眼 + 歪头 → 眼神右移倾身 + 双问号弹出 → 抬眉轻晃循环 | 轻微 |
| `surprised` | 3 | `1024×1024` | `3072×1024` | `170 ms` | 大白眼缩瞳蹲蓄力 → **整身腾空最高点** + `!`/放射线 → 落地压缩 + 汗滴弹出 | 快速 |
| `sleepy` | 3 | `1024×1024` | `3072×1024` | `480 ms` | 闭眼微垂 + 小泡泡 → 泡泡膨胀 + `Zzz` 上浮 → 泡泡轻破 + 点头柔和循环 | 缓慢 |
| `wake-up` | 4 | `1024×1024` | `4096×1024` | `320 ms` | 闭眼蜷缩 → 半睁打哈欠起身 → **完全伸懒腰 + 早茶热气蒸汽升腾 + 晨曦渐强** → 睁眼恢复精神 + 蒸汽消散 | 渐进 |
| `low-battery` | 3 | `1024×1024` | `3072×1024` | `480 ms` | 垂眼泪光塌缩 + 红电池 1 格实亮 → 疲惫叹气微沉 + 红格闪烁熄灭 → 缓慢眨眼 + 红格高亮闪烁 | 缓慢 |

---

## 3. 后续 ESP32-S3 固件接入建议（待验收后实施）
- 本阶段保留完整的 `1024×1024` / `480×480` 无损 RGBA 母版与可编辑 SVG，**未预压成 RGB565 固件二进制**。
- 待设计验收定稿后，建议结合目标设备 `ui_shell` 中小悦所在显示区尺寸（当前宠物主区为 `336×336` 或全屏 `480×480`），将 6 组动画下采样并通过 `ARGB8888` 或 RLE/LZ4 解压至 8 MB PSRAM 帧缓存进行播放，即可保留水彩柔滑透明抗锯齿与 `#0B162C` 深色背景完美融合。

---

## 4. 版权、设计来源与商业授权档案（第 十 节记录）

| 档案条目 | 记录内容 |
|---|---|
| **原始 IP 名称** | 笑虾虾（Xiao Xia Xia），出自《广府早茶双人 IP 设计：笑虾虾 · 笑包包》 |
| **原始设计者** | **梁梓琳** |
| **原始参考文件** | `广府点心双人IP · 笑虾虾与笑包包.pdf`（仓库根目录，完整原图提取于 `source/original_reference/`） |
| **授权依据说明** | 项目负责人已明确说明公司具备使用该原创 IP 的授权；本资产包按项目方确认的授权基础制作。 |
| **交付档案确认范围** | 为合规留档，请公司与原创设计者（梁梓琳）在正式量产或商用前完成并归档以下 5 项书面授权范围确认： |
| 1. 修改与衍生设计 | 原创形象针对智能硬件屏幕的重绘、分帧拆分、表情扩展及特效再创作权限 |
| 2. 动画制作权 | 基于原设定的 2D 帧动画、Sprite Sheet、GIF 及交互状态演绎权限 |
| 3. 商业设备内嵌 | 在 ANYUE Pixel Buddy 等商业硬件固件与 UI 中内嵌、分发和长期展示权限 |
| 4. 生产与客户赠送 | 设备量产销售、商业试用及作为礼品赠送客户的使用权限 |
| 5. 宣传与衍生品 | 产品官网/海报/包装宣传物料及贴纸、毛绒、文创等衍生周边使用权限 |
