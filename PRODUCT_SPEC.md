# ANYUE Pixel Buddy — V1 Product Specification

## 1. Product concept

A branded, pocket-size digital companion for Guangzhou Anyue Information Technology Co., Ltd. Visual direction: dark navy interface, Anyue red brand accents, cyan sensing/data accents, pixel-art quadcopter/robot mascot. The character is named **小悦 (Xiaoyue)**. Use official company/“悦先行” brand assets only after they are supplied and approved; do not invent product facts or draw a replacement logo.

V1 focuses on four useful applications, not games:

1. Digital Pet
2. Clock & Weather
3. Market
4. Voice Assistant — 小悦

### 1.1 Character naming and brand assets

**小悦 is the single product persona.** The same character is the pixel mascot in the Digital Pet app, the voice of the assistant, and the subject of the boot/shutdown animation. The earlier working names “安小巡” (robot) and “小跃” (assistant) are retired; they must not appear in UI copy, code identifiers, asset names or documentation.

Two asset packs are the authoritative visual source. They are committed to this repository and must not be re-authored ad hoc:

| Pack | Scope | Notes |
|---|---|---|
| `xiaoyue_pack/` | Pixel mascot | 48×48 logical pixels scaled 10× to 480×480. 49 frames across 13 animation sets, native and pre-scaled frames, sprite sheet with `spritesheet.json` timing, scene backgrounds, Pillow generator script |
| `logo_anim_pack/` | 「悦先行」logo animation | 480×480 at 25 fps. Boot 4.0 s (100 frames), shutdown 3.6 s (90 frames); light and dark variants; PNG frame sequences, MP4/GIF previews, static logo, layered logo |

Design intent for the animation: boot fades in the background, a red arc sweeps from lower-left to upper-right, the characters 「悦」「先」「行」rise and resolve from blurred to sharp in sequence, a highlight sweeps across, then the frame holds. Shutdown reverses this order and ends on pure black so it meets panel power-off. Both sequences begin and end on black to join cleanly with power transitions.

Implementation note: the firmware does not replay the MP4/GIF. `anyue-pixel-buddy/tools/gen_brand_assets.py` extracts 「悦」「先」「行」 and the red arc from `logo_layers/logo_dark_transparent_480.png` into four A8 masks plus a highlight strip (52 KB total), and `ui_splash.c` animates them with LVGL — the arc is revealed by a clipping box, each glyph rises and fades independently, and the backdrop colour is mixed between brand navy and black. Glyphs are never re-typed with a system font or redrawn.

## 2. Main navigation and home dashboard

Use four primary destinations with a persistent, simple navigation affordance. The home screen may show a small clock/weather/market summary and the mascot, but must remain uncluttered. Screen resolution is 480×480. Prefer readable Chinese text, large touch targets, concise cards, and restrained transitions. Support a dark theme; do not render large UI pages as static full-screen bitmaps.

A **system Settings panel** is accessible from a gear icon/status panel on the Home screen and remains reachable from all four applications. It is a system function, not a fifth primary app. A compact status area may show Wi-Fi state, battery SOC/charging state and time. Settings and Power Manager are shared services; applications must not implement their own copies of Wi-Fi, audio volume, brightness, battery or screen-timeout controls.

## 3. Application requirements

### 3.1 Digital Pet — 小悦

- Pixel-art character: friendly quadcopter + robot hybrid; white/light body, Anyue-red identity detail, cyan pixel eyes/sensor lights, four visually clear rotor pods.
- States: idle, blink, happy, curious, surprised, focused, sleepy, wake-up, low-battery. Each state maps to a shipped animation set; `focused` is expressed by the `scan` / `route` sets. Keep animation sets consistent in scale, pivot and palette.
- Interactions: tap character, swipe/change view, device shake and tilt via QMI8658. Debounce gestures and prevent accidental triggers while touching the screen.
- Persistent data: interaction count, pet mood/level/unlocked expressions. Batch writes; never write Flash on every animation frame.
- The pet is a companion/brand experience, not a game. No score loops or arcade mechanics.

Animation sets shipped in `xiaoyue_pack/` — **13 sets, 49 frames**, sprite sheet 8 columns × 7 rows, 48×48 per cell. Timings in milliseconds; `spritesheet.json` is authoritative.

| Animation | Frames | Per-frame ms | Intent |
|---|---|---|---|
| `idle` | `ready_0/1` alternating, blink inserted | 700 (blink 90–110) | standby breathing + blink |
| `blink` | `ready_0` → `blink_0/1/2` | 1500 / 90 / 110 / 90 | standalone blink |
| `walk` | `walk_0..3` | 150 | stepping in place; translate in code |
| `scan` | `scan_0..7` | 120 | eye sweep, antenna signal rings |
| `happy` | `happy_0..3` | 300 | bright eyes, smiling mouth, floating hearts, arms raised |
| `curious` | `curious_0..3` | 350 | mismatched eye sizes, looking around, floating question mark |
| `surprised` | `surprised_0..3` | 150 / 200 / 200 / 600 | wide white eyes, open mouth, hop with shrunken shadow, radiating lines + sweat drop |
| `sleepy` | `sleepy_0..3` | 500 | half-closed → closed eyes with nod, `zZ`, dimmed antenna and dark-blue chest light |
| `wake-up` | `wake-up_0..5` | 400 / 250 / 250 / 500 / 250 / 600 | closed eyes → yawn → stretch with `^ ^` → settle → sparkle, antenna relights, leads into `idle` |
| `low-battery` | `low-battery_0..3` | 400 | drooping eyes and mouth, body sinks, red battery icon and chest light blink |
| `found` | `found_0/1` | 600 | target detected, amber eyes + exclamation |
| `route` | `route_0/1` | 600 | route planned, focused eyes + waypoints |
| `done` | `done_0/1` | 600 | task complete, smiling eyes + sparkles |

Catchphrases map to animations: 「巡检任务准备就绪!」→ `idle` (green chest light), 「发现新目标!」→ `found` (amber), 「航线规划完成!」→ `route` (blue), 「任务完成，干得漂亮!」→ `done` (pink); scanning/patrolling uses `scan` or `walk`.

Implementation note: the pet is the home screen. `ui_pet.c` renders from one ARGB8888 sprite sheet embedded in flash and, on each frame change, expands the 48×48 cell by an integer factor (7×) into a 336×336 RGB565 buffer in PSRAM, compositing the sprite over the fixed background colour. LVGL's own scaled-image path is deliberately not used — it allocates strip buffers repeatedly (MAX_BUF_SIZE ≈ 3.8 KB) and cannot sustain the frame rate. `services/pet_state.c` owns the state machine, mood/level progression and batched NVS persistence (≥30 s between writes, on a dedicated task). Shake detection samples the QMI8658 at 10 Hz.

Frame IDs use hyphens in two sets (`wake-up_*`, `low-battery_*`). Treat them as opaque strings from `spritesheet.json` and map to valid C identifiers at build or load time; do not assume an underscore-only naming scheme.

All six previously missing states are now generated by `xiaoyue_pack/xiaoyue_generate.py`. Do not hand-patch frames — extend the generator so the palette, 48×48 grid and sprite-sheet layout stay consistent.

### 3.2 Clock & Weather

- Display current time, weekday/date, selected city, weather icon/description, temperature and last-update time, alongside the official company logo.
- Time zone default: `Asia/Shanghai`. Synchronize via SNTP when connected; maintain time with PCF85063 RTC when offline.
- Default weather city: Guangzhou. There is no GPS; make city configurable (a small city selector or configuration setting).
- Retrieve weather through the HTTPS backend gateway. Cache the last valid response and timestamp; display “离线/数据更新时间” when stale. Use a moderate refresh interval (e.g. 30–60 minutes), not continuous polling.
- A provider such as Open-Meteo may be used for prototype testing. Its free API is non-commercial only; for a branded company promotional device, obtain a commercial licence or use another provider whose terms permit the intended use. Keep attribution where required.

### 3.3 Market

- Default display: Shanghai Composite Index, internal instrument identifier `SSE:000001` (display label: 上证指数).
- Allow the user to enter a six-digit security code using an on-screen numeric keypad. Resolve exchange/instrument on the backend; handle ambiguous codes explicitly. Save the selected instrument locally.
- Display name, last price, absolute change, percentage change, market/open-closed status and quote timestamp. Clearly label delayed/stale data.
- Refresh at a sensible interval during trading sessions (initial target 15–30 seconds, configurable); reduce polling outside trading hours and use cache/offline fallback.
- Production data source must have documented rights for real-time display and redistribution on a commercial/promotional device. If such a licence is not available, use a properly licensed delayed feed and label it as delayed. Do not scrape undocumented web endpoints or misrepresent delayed data as real-time.
- This is an information display only, not investment advice or a trading terminal.

### 3.4 Voice Assistant — 小悦

- Push-to-talk interaction in V1: user taps/holds a microphone control, recording indicator is visible, then audio is uploaded. Do not leave microphones always listening.
- The assistant speaks as 小悦, the same character shown in the Digital Pet app; copy, tone and avatar must stay consistent between the two.
- Use board ES7210 dual-mic input and ES8311/amp/speaker output through the validated BSP audio layer.
- Recommended server flow: device records a short utterance → HTTPS gateway → DeepSeek ASR → DeepSeek chat model with function/tool calling → validated action proposal → device confirmation → local persistence → DeepSeek TTS (or another approved TTS provider) → audio playback.
- DeepSeek provides an ASR API that accepts a complete audio file and returns a transcript (not streaming ASR); its TTS supports full-text and WebSocket streaming output. Design V1 as record-then-upload, not low-latency continuous conversation.
- Assistant actions: create/list/complete to-do; create/list/cancel reminder; create/list/delete note. Confirm date/time interpretations and destructive operations before saving.
- Persist personal to-dos, reminders and notes locally on the device. Keep API keys on the backend. Do not retain raw recordings by default.
- Reminder behavior: support reminders while the device is running or in a validated sleep mode. Until RTC/PMU wake-from-sleep behavior has been tested on this exact board revision, do not promise that reminders will wake a fully powered-off device; show overdue reminders on next boot.
- If network or AI service is unavailable, show a clear retry/offline message; local notes and previously saved tasks must remain accessible.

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

- **Boot / shutdown:** full-screen 「悦先行」logo animation from `logo_anim_pack/`; boot on power-up, shutdown before panel power-off.
- **System Settings:** accessible using a gear icon / status panel from Home and all applications; provides Wi-Fi, volume, brightness, battery/runtime, screen timeout and power-key behavior.
- **Home/Pet:** mascot, time summary, weather summary, selected market quote summary, four main destinations and a compact status area.
- **Pet:** full-screen character with touch/motion response and mood status.
- **Clock:** large time/date, city/weather card, company logo.
- **Market:** index/stock name, large quote, change/% change, timestamp, code-entry keypad.
- **小悦:** push-to-talk screen, recording/listening/thinking/speaking states, transcript/reply, pending action confirmation, to-do/reminder/note views.

Avoid placing too many details on one screen. The primary interaction must remain usable at arm's length on a 2.16-inch display.

## 7. Development order and acceptance

1. **Board smoke test:** build and flash the untouched official `02_lvgl_demo_v9`; verify AMOLED, touch and stable boot.
2. **BSP baseline:** create a minimal app using the official managed BSP; verify display, touch, RTC, IMU, PMU and audio independently.
3. **UI shell:** implement navigation and all four empty page shells; compile and test touch navigation.
4. **Brand assets:** integrate `xiaoyue_pack/` sprite pipeline and the `logo_anim_pack/` boot/shutdown sequence; verify nearest-neighbour rendering, animation timing, black-to-black transitions and the measured flash cost of the chosen frame format.
5. **Digital Pet:** implement sprite rendering, state machine, touch/IMU interactions and persistence.
6. **Clock & Weather:** implement RTC/SNTP/timezone, weather gateway, cache and offline display.
7. **Market:** implement keypad/code validation, quote gateway, refresh/cache and stale/delayed labels.
8. **小悦:** implement push-to-talk, upload, ASR/chat/tool proposals, confirmation, local storage, TTS playback.
9. **System Settings & Power Manager:** Wi-Fi setup, volume, brightness, AXP2101 E-Gauge, runtime estimate, timeout options, physical PWR key behavior.
10. **Reliability/release:** battery, sleep/wake, network failure, API timeout, long-run stability, per-device ID and factory test.

Every milestone must compile and have an explicit hardware test checklist. For Settings/Power Manager specifically, verify PWR short press, PWR long press, display timeout, wake path, charging indication, SOC calibration and standby current on the actual board. A passing compile is not equivalent to passing hardware validation.
