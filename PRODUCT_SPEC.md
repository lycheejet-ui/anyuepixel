# ANYUE Pixel Buddy — Product Specification (Xiaoxiaxia Edition)

## 1. Product concept

A branded, pocket-size Cantonese smart desktop companion on a 2.16-inch `480×480` AMOLED for Guangzhou Anyue Information Technology Co., Ltd. Design principle: **大图形、大字体、少文字、强识别、直接操作** — dark AMOLED base, Anyue red (`#ED0006`) accents, calm tech mint (`#7CFFD6`), and the Cantonese dim-sum mascot **笑虾虾 (Xiao Xia Xia)**.

The firmware has exactly four full-screen `480×480` modules navigated linearly left/right (`笑虾虾 → 天气与日历 → 股票行情 → 笑虾虾语音`):

1. Mascot — 笑虾虾
2. Weather & Calendar — 天气与日历（单击切换双模式）
3. Market — 股票行情（极简三行）
4. Voice Assistant — 笑虾虾（Voice-First）

### 1.1 Character naming and brand assets

**笑虾虾 (Xiao Xia Xia) is the single product persona**, based on the Cantonese shrimp dumpling (*har gow*, homophone for 笑哈哈) from the original duo IP `广府点心双人IP · 笑虾虾与笑包包.pdf`. The earlier working names “安小巡”, “小跃”, and the retired robot mascot **“小悦”** are **deprecated** and replaced across Stages 1–5.

| Pack | Scope | Notes |
|---|---|---|
| `assets/mascot/xiaoxiaxia/` | Xiao Xia Xia mascot | Master illustrations, 6 emotion poses (`happy`, `curious`, `surprised`, `sleepy`, `wake-up`, `low-battery`), 20 animation frames, sprite sheets & style guide |
| `assets/ui_redesign/` | Full 4-module UI & flow specs | Approved `480×480` UI mockups, 1:1 typography audits, `WEATHER_CALENDAR_SPEC.md`, `MARKET_UI_SPEC.md`, `VOICE_ASSISTANT_SPEC.md` |
| `yuexianxing_anyue_pack_v2/` | 「悦先行 + 广州安粤」brand lockup | Active boot (`4.2 s`) & shutdown (`3.9 s`) A8 masks (`ui_splash.c`) |
| `xiaoyue_pack/` & `logo_anim_pack/` | Deprecated V1 packs | Archived read-only; temporarily used only during Stage 1 shell scaffolding before Stage 2 mascot cutover |

## 2. Main navigation and Settings overlay

- **Zero persistent chrome**: No top status bar (`48 px` removed) and no bottom Tab Bar (`52 px` removed). Every module owns the full `480×480` canvas with only a subtle passive 4-dot indicator at the bottom edge.
- **Horizontal linear paging (`Δx >= 50 px`, axis-locked `|Δx| >= 1.5|Δy|`, `180–240 ms` slide)**: One module per swipe (`0 ↔ 1 ↔ 2 ↔ 3`), no wrap-around. Active page pauses background timers when left or when entering `DISPLAY_OFF`.
- **Independent swipe-up Settings overlay (`Δy <= -60 px`)**: Accessible from any main module without destroying/re-initializing the active page. Swipe down at `scroll_top == 0` (or tap the Back button) returns to the exact previous module. Gesture locks protect push-to-talk, keypad overlays, and settings sliders.
- **Typography (`>= 20 px` principle floor)**: Core digits `48–104 px`, page titles `30–34 px`, CJK body `26–28 px`, labels `24–26 px`, secondary info `22 px` (`< 20 px` text prohibited).

## 3. Application requirements

### 3.1 Mascot — 笑虾虾

- Full-screen crystal shrimp-dumpling mascot in centered `480×480` framing with subtle level pill (`Lv.N`) and optional short speech bubbles (`哈哈~`, `早晨好`, `你来啦`, `该休息啦`).
- Six emotion states (`happy`, `curious`, `surprised`, `sleepy`, `wake-up`, `low-battery`) driven by independent `pet_state` state machine, touch tap, QMI8658 10 Hz shake detection, low battery (`<15%` not charging), and `DISPLAY_OFF` suspension.
- Batched NVS persistence (`>= 30 s` throttle on low-priority task + `pet_state_flush()` on shutdown); never write Flash per animation frame.

### 3.2 Weather & Calendar（双模式）

- Single `480×480` page container toggling between **Weather** (default on boot) and **Calendar** on clean screen tap (`< 15 px`, `160–220 ms` fade/slide).
- **Weather**: Rounded-square atmospheric widget with 7 weather-reactive gradients (`sunny`, `cloudy`, `overcast`, `rainy`, `thunder`, `snowy`, `night`) and restrained `缓存` pill when offline/stale; displays ONLY top-left city (default `广州`), airy `84–100 px` current temp, unified vector icon + short condition, bottom `最高 / 最低`. No AQI/humidity/wind/UV clutter.
- **Calendar**: Distinct dark ink-teal & champagne-gold palette showing `64–76 px` Gregorian date, `30–34 px` weekday, `26–28 px` deterministic lunar date (`1900–2100` HKO calculation), and short `22–26 px` jade `宜` / cinnabar `忌` from verified data sources (hidden/unavailable when unverified, never fabricated by LLM). Timezone `Asia/Shanghai` (`CST-8`), midnight rollover refresh.

### 3.3 Market（极简三行）

- Minimal matte slate rounded-square widget (`SSE:000001` default, supports 6-digit A-share & multi-market lookup e.g. `QCOM` / `00700`).
- Strictly 3 visual rows: Row 1 Name + Code + compact `实时/延迟/休市/缓存` status (tap Row 1 to open code keypad with swipe lock); Row 2 airy tabular `88–104 px` price (auto-sized by digits); Row 3 unified `30–36 px` change + `%`.
- Market-accurate tasteful colors: A-share & HK red-up / green-down; US green-up / red-down; flat neutral gray. Zero K-lines, sparklines, volume, or extra indicators. Fixed-point integer math (`×1000`, basis points).

### 3.4 Voice Assistant — 笑虾虾

- Voice-First, Mascot-Driven Push-to-Talk interface sharing **笑虾虾** facial expressions across `IDLE` (`按住说话`), `LISTENING` (`我在听`, teal acoustic waves, **ZERO live transcript**), `THINKING` (`curious` pose + `想一想…`), `SPEAKING` (talking mascot + waves + 2–3 line `28–36 px` core summary + `按住打断` TTS barge-in), `SUCCESS` (`happy` pose + short task result), `CANCELLED`, and friendly `ERROR` states (TTS error preserves screen answer text).
- Zero user prompt display, zero phone chat bubbles/history, zero error codes. Structured allowlist action confirmation (`todo_*`, `reminder_*`, `note_*`) stored locally in `storage` SPIFFS (`7 MB`), backend HTTPS `POST /v1/assistant/turn` (`audio/wav`).

## 4. System Settings & Power Management

### 4.1 Settings panel

Provide a system-level Settings panel reachable from Home and from every app. It must include:

- **Wi-Fi:** scan available 2.4GHz networks; select SSID; enter password using an on-screen keyboard; connect/disconnect; show connected SSID and connection state; allow forgetting saved networks. Save credentials in NVS using the ESP-IDF Wi-Fi configuration path. Never show saved passwords in clear text after connection and never print credentials to logs.
- **Volume:** master output level slider 0–100 and mute toggle. Apply through the validated ES8311/codec/amplifier control path. Persist the setting. Keep microphone capture gain separate from speaker volume.
- **Screen brightness:** AMOLED brightness slider 10–100 (or the safe range supported by the validated BSP), apply immediately, and persist. Default target: 65%; the exact safe minimum must be measured to avoid unstable panel behavior.
- **Battery:** show E-Gauge SOC percentage, charging/not-charging state, USB input presence where available, and battery voltage. AXP2101 includes an E-Gauge fuel gauge with OCV/coulomb-counting/calibration and an SOC percentage output; use the validated BSP/PMU driver API rather than a guessed register implementation. Configure/calibrate for the actual battery supplied with this board. The factory Settings app also demonstrates Wi-Fi configuration, brightness, volume and battery ADC voltage.
- **Estimated remaining runtime:** display an approximate hours/minutes estimate derived from filtered recent SOC consumption and recent usage mode. Do not treat nominal battery capacity (e.g. 1000mAh) as sufficient to calculate a fixed runtime. After boot, battery replacement, charging-state transitions or insufficient history, show “正在估算”. Show “充电中” while charging; optionally add time-to-full only after validation. Mark all runtime values as estimates.
- **Screen timeout:** user-selectable values `30s`, `1m`, `2m`, `3m`, `5m`, `10m`, `15m`; default `1m`. Reset the inactivity timer on touch/button interaction. Pause/suspend timeout while recording audio, playing TTS/audio, or during a user-confirmation flow that must remain visible.
- **Power key:** a short press of the physical PWR key should turn the display off; another short press should wake the display. A long press is separate and follows the AXP2101 PMU full power-off behavior. The PWR button is wired to the AXP2101 `PWRON` input, not to an ordinary ESP32 GPIO; GPIO16 is `SYS_OUT`. Detect short/long events through the PMU event/status API. Verify on the exact board that short-press events can be detected while the display is off. Do not claim touch wake or deep-sleep wake until tested. If a reliable PWR short-press wake path is unavailable in the selected sleep mode, keep the MCU in a mode that can poll the PMU event, or provide GPIO18 as a clearly documented fallback.
- **Power off (software):** the Settings panel exposes a `Power Off` action equivalent to a long PWR press — it plays the shutdown animation, then cuts power through the PMU. If the PMU refuses the shutdown, the system must fully roll back to `ACTIVE`: remove the splash overlay, restore the pre-shutdown mute and screen-timeout state, resume normal key polling and allow a retry. It must never remain in a blank or unresponsive state after a failed shutdown.

### 4.2 Power states

Implement distinct states rather than treating all screen-off behavior as system shutdown:

1. `ACTIVE`: normal UI, screen and touch on.
2. `DIMMED`: lower brightness after an optional pre-timeout interval (may be omitted in V1 if unnecessary).
3. `DISPLAY_OFF`: AMOLED display off; stop pet/UI animation; disable idle amplifier; reduce Wi-Fi activity and CPU load. Preserve RTC and local task/reminder state. Short PWR press returns to `ACTIVE`.
4. `SYSTEM_POWER_OFF`: AXP2101 PMU has shut down system rails after the hardware long-press/off action. Power-on follows the PMU PWRON configuration. This is not the normal screen timeout state.

Do not enter ESP32 deep sleep until the PWR-key wake path and any required RTC/reminder wake behavior are proven on the actual board revision. A low-duty light-sleep/timer-polling implementation may be used if required to detect the AXP2101 PWRON event; measure its real standby current. Keep the display timeout independent from background RTC timekeeping.

### 4.3 Battery and runtime estimation

- Use AXP2101 E-Gauge SOC as the primary percentage source; read voltage and charging/input status as supplemental telemetry.
- Confirm the actual battery model/capacity in the production BOM. The optional 1000mAh pack must not be assumed if another pack is supplied.
- Use the PMU gauge's battery learning/calibration behavior as supported by the board configuration. Validate reported SOC across charge/discharge cycles.
- Estimate time remaining from a smoothed SOC-consumption rate over a sufficiently long observation window and/or validated operating-mode consumption profiles. Avoid unstable minute-by-minute jumps. Display “正在估算” when the data window is insufficient, charging, or SOC behavior is inconsistent.
- Low-battery warnings should use a configurable threshold and must not replace hardware low-voltage/PMU protection.

## 5. Backend boundary

The ESP32 is not the place to store third-party API secrets or integrate fragile provider-specific quote/weather APIs. Implement a small HTTPS gateway with normalized contracts, for example:

- `GET /v1/weather?city_id=guangzhou`
- `GET /v1/market/quote?instrument=SSE:000001`
- `GET /v1/market/lookup?code=600000`
- `POST /v1/assistant/turn` (short audio or transcript; returns assistant text/audio reference and structured proposed actions)

The endpoint shapes above are proposed application contracts, not existing provider endpoints. Backend must cache weather/market data, apply timeouts/rate limits, validate provider responses, attach source/update timestamps, and keep provider credentials server-side. Device must validate the schema and user-confirm any model-proposed write action.

## 6. UI navigation

- **Boot / shutdown:** full-screen `yuexianxing_anyue_pack_v2` sequence (`Power On → Black → Boot → UI`, shutdown → pure black).
- **Four full-screen modules (`0..3` linear carousel):** `笑虾虾` ↔ `天气与日历` ↔ `股票行情` ↔ `笑虾虾语音` via horizontal swipe (`Δx >= 50 px`), zero Tab Bar.
- **System Settings overlay:** swipe up (`Δy <= -60 px`) from any main module; swipe down at scroll top (or Back button) returns to exact prior module.

## 7. Refactoring execution roadmap (Stage 0–7)

Follow `FIRMWARE_REFACTOR_MIGRATION.md`:
- Stage 0: Baseline & Spec Alignment
- Stage 1: Core Architecture & Unified Four-Page UI Shell (`ui_page`, `ui_gesture`, `ui_navigation`, `ui_theme`, `ui_shell`, swipe Settings)
- Stage 2: Mascot Migration (笑虾虾 6-state animation & `pet_state`)
- Stage 3: Weather & Calendar Dual-Mode Page
- Stage 4: Simplified 3-Row Market Page
- Stage 5: Voice-First 笑虾虾 Voice Assistant Page
- Stage 6: Settings & Power Integration
- Stage 7: Full Integration, Memory/PSRAMP/DMA Stress & Hardware Verification Checklist

Every stage must pass host unit tests (where applicable) and `idf.py -B build_clean build`, explicitly separating Compile PASS / Unit Test PASS / Hardware Test PASS or NOT RUN.
