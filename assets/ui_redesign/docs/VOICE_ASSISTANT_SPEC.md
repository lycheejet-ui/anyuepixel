# ANYUE Pixel Buddy — 笑虾虾语音助手（Voice-First, Mascot-Driven）设计规范

> 所属模块：四个全屏主模块之**第四模块**（原「语音助手」正式更名为 **笑虾虾**，`480×480` 2.16 英寸 CO5300 AMOLED）  
> 核心理念：**Voice First, Visual Feedback Second.** — 笑虾虾作为语音助手视觉化身，屏幕只展示角色状态、交互反馈与简洁答案摘要，完整答案由语音播报。

---

## 1. 严禁展示项（与手机聊天软件彻底区分）

- **严禁**展示语音识别实时转录文字或用户说话字幕。
- **严禁**展示用户提问原文、手机对话气泡列表或聊天历史记录。
- **严禁**展示模型推理耗时、API 地址、Token、HTTP 状态码等工程技术信息。
- **严禁**因为回答较长而缩小字号（`< 20 px`）或开启整段文本自动滚动。

---

## 2. 吉祥物表情映射与五+一界面状态

全部画面统一采用 `464×464 px` 圆角方形 AMOLED 容器（`#131E29 → #0B121A` 低饱和深墨底），点缀 `#ED0006` 品牌红麦克风按钮与 `#6ED3C5` 低饱和科技声波/思考粒子。

| 状态 | 交付文件 | 笑虾虾资产与表情 | 视觉元素与文案约束 |
|---|---|---|---|
| **IDLE（待机）** | [voice_idle.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_idle.png) | [`base_front_1024.png`](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_idle.png) 正面自然友好 | 居中笑虾虾 + 底部大号红色圆形麦克风（`72–88 px` 热区）+ `按住说话`（`26 px`） |
| **LISTENING（正在聆听）** | [voice_listening.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_listening.png) | [`base_3quarter_1024.png`](file:///Users/JethroLai/agy-test/anyuepixel/assets/mascot/xiaoxiaxia/style_guide/base_3quarter_1024.png) 侧耳倾听 | 环绕低饱和青绿声波双环与声粒子 + 红色录音点 + `我在听`（`30 px`）+ `松开结束`（`24 px`），**零转录文字** |
| **THINKING（正在思考）** | [voice_thinking.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_thinking.png) | [`curious.png`](file:///Users/JethroLai/agy-test/anyuepixel/assets/mascot/xiaoxiaxia/static/curious.png) 好奇歪头 | 柔和青绿思考三点轻动效 + `想一想…`（`30 px`），克制平稳不闪烁 |
| **SPEAKING（正在回答）** | [voice_speaking.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_speaking.png)<br>[voice_speaking_long.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_speaking_long.png) | [`happy_01.png`](file:///Users/JethroLai/agy-test/anyuepixel/assets/mascot/xiaoxiaxia/animation/happy/happy_01.png) 张口说话 | 上方紧凑笑虾虾 + 两侧随音频节奏轻跳动的青绿声波条；中间 `34–36 px` 核心答案 + `28 px` 2–3 行简短摘要；底部 `按住打断`（`52 px` 胶囊） |
| **SUCCESS（任务完成）** | [voice_success.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_success.png) | [`happy.png`](file:///Users/JethroLai/agy-test/anyuepixel/assets/mascot/xiaoxiaxia/static/happy.png) 开心笑脸 | 玉色对勾 + `提醒已设置` / `记好啦！` / `完成啦！`（`32 px`）+ 一行关键任务/时间（`28 px`） |
| **ERROR（友好异常）** | [voice_error_network.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_error_network.png)<br>[voice_error_tts.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/screens/voice_error_tts.png) | 正面温柔降暗光晕 | `网络开小差了` / `再试一次吧` + `按住重试`；TTS 播放失败时**保留屏幕回答文字**并附 `语音播报不可用` |

---

## 3. 交互与完整状态转换规则

详见状态转换图：[voice_state_machine.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/diagrams/voice_state_machine.png) · [voice_state_machine.svg](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/diagrams/voice_state_machine.svg)。

1. **Push-to-Talk（按住说话）**：按下麦克风区域立即调用 `ui_shell_set_gesture_lock(true)` 锁定左右切页，进入 `LISTENING`；手指上滑超过撤回区或录音过短可直接取消退回 `IDLE`；松开后提交语音进入 `THINKING`。
2. **Barge-in（播报中随时按住打断）**：在 `SPEAKING`（或 `SUCCESS`）状态再次按住底部的 `按住打断` 区域，系统立即中止当前 TTS 音频播放，无缝切入新一轮 `LISTENING` 录音。
3. **播报结束**：TTS 播报完成后保持回答摘要短暂停留（便于阅读确认），静默超时后平滑归位至 `IDLE`。
4. **友好文案全集（零错误码）**：
   - 麦克风不可用：`麦克风不可用`
   - 网络断开：`网络开小差了`
   - 请求失败：`再试一次吧`
   - 未识别到有效语音：`没听清，再说一次`
   - TTS 失败：保留屏幕回答文字，仅补充提示 `语音播报不可用`

---

## 4. 回答内容压缩与事实一致性规范

| 问答类型 | 屏幕摘要策略 | 语音播报 |
|---|---|---|
| **简单问答** | 直接显示 1 行答案（`34–38 px`） | 完整自然口语回复 |
| **天气查询** | 单行气象与温度摘要（如 `广州今天多云 / 20°~26° 体感舒适`） | 详细穿衣与出行建议 |
| **股票行情** | 标的 + 关键价格与涨跌幅 | 完整盘口解说 |
| **复杂/长篇问题** | 最多 **2–3 行**核心结论摘要，不滚屏、不缩字 | 播报完整全文 |
| **待办与提醒** | 进入 `SUCCESS` 状态，展示完成提示 + 事项名称与时间 | 简短确认语音 |

> **严格一致性要求**：屏幕摘要必须由服务端 `/v1/assistant/turn` 随完整语音回复同步下发结构化短摘要（`display_title` / `display_summary` / `intent_status`），保证屏幕事实与语音播报完全一致，绝不在端侧另行改写或凭空编造结论。

---

## 5. 字体实寸规范与全量预览链接

- 1:1 `480×480` 字体验收图：[typography_voice_480.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/previews/typography_voice_480.png)（核心答案 `36 px`、状态 `30 px`、回答正文 `28 px`、提示 `26 px`、操作 `24 px`、异常微标 `22 px`，严格无 `< 20 px` 小字）。
- 全八态对比画廊：[voice_states_gallery.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/previews/voice_states_gallery.png)
- 2.16 英寸深色 AMOLED 真机 1:1 预览：[device_preview_dark_oled.png](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/previews/device_preview_dark_oled.png)
- 可复现渲染脚本：[render_voice_ui.py](file:///Users/JethroLai/agy-test/anyuepixel/assets/ui_redesign/voice/tools/render_voice_ui.py)
