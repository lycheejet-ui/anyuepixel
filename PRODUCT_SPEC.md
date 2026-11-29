# ANYUE Pixel Buddy — V1 Product Specification

## 1. Product concept

A branded, pocket-size digital companion for Guangzhou Anyue Information Technology Co., Ltd. Visual direction: dark navy interface, Anyue red brand accents, cyan sensing/data accents, pixel-art quadcopter/robot mascot. Character working name: **安小巡**. Use official company/“悦先行” brand assets only after they are supplied and approved; do not invent product facts or draw a replacement logo.

V1 focuses on four useful applications, not games:

1. Digital Pet
2. Clock & Weather
3. Market
4. Voice Assistant — 小跃

## 2. Main navigation and home dashboard

Use four primary destinations with a persistent, simple navigation affordance. The home screen may show a small clock/weather/market summary and the mascot, but must remain uncluttered. Screen resolution is 480×480. Prefer readable Chinese text, large touch targets, concise cards, and restrained transitions. Support a dark theme; do not render large UI pages as static full-screen bitmaps.

## 3. Application requirements

### 3.1 Digital Pet — 安小巡

- Pixel-art character: friendly quadcopter + robot hybrid; white/light body, Anyue-red identity detail, cyan pixel eyes/sensor lights, four visually clear rotor pods.
- States: idle, blink, happy, curious, surprised, focused, sleepy, wake-up, low-battery. Keep animation sets consistent in scale, pivot and palette.
- Interactions: tap character, swipe/change view, device shake and tilt via QMI8658. Debounce gestures and prevent accidental triggers while touching the screen.
- Persistent data: interaction count, pet mood/level/unlocked expressions. Batch writes; never write Flash on every animation frame.
- The pet is a companion/brand experience, not a game. No score loops or arcade mechanics.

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

### 3.4 Voice Assistant — 小跃

- Push-to-talk interaction in V1: user taps/holds a microphone control, recording indicator is visible, then audio is uploaded. Do not leave microphones always listening.
- Use board ES7210 dual-mic input and ES8311/amp/speaker output through the validated BSP audio layer.
- Recommended server flow: device records a short utterance → HTTPS gateway → DeepSeek ASR → DeepSeek chat model with function/tool calling → validated action proposal → device confirmation → local persistence → DeepSeek TTS (or another approved TTS provider) → audio playback.
- DeepSeek provides an ASR API that accepts a complete audio file and returns a transcript (not streaming ASR); its TTS supports full-text and WebSocket streaming output. Design V1 as record-then-upload, not low-latency continuous conversation.
- Assistant actions: create/list/complete to-do; create/list/cancel reminder; create/list/delete note. Confirm date/time interpretations and destructive operations before saving.
- Persist personal to-dos, reminders and notes locally on the device. Keep API keys on the backend. Do not retain raw recordings by default.
- Reminder behavior: support reminders while the device is running or in a validated sleep mode. Until RTC/PMU wake-from-sleep behavior has been tested on this exact board revision, do not promise that reminders will wake a fully powered-off device; show overdue reminders on next boot.
- If network or AI service is unavailable, show a clear retry/offline message; local notes and previously saved tasks must remain accessible.

## 4. Backend boundary

The ESP32 is not the place to store third-party API secrets or integrate fragile provider-specific quote/weather APIs. Implement a small HTTPS gateway with normalized contracts, for example:

- `GET /v1/weather?city_id=guangzhou`
- `GET /v1/market/quote?instrument=SSE:000001`
- `GET /v1/market/lookup?code=600000`
- `POST /v1/assistant/turn` (short audio or transcript; returns assistant text/audio reference and structured proposed actions)

The endpoint shapes above are proposed application contracts, not existing provider endpoints. Backend must cache weather/market data, apply timeouts/rate limits, validate provider responses, attach source/update timestamps, and keep provider credentials server-side. Device must validate the schema and user-confirm any model-proposed write action.

## 5. UI navigation

- **Home/Pet:** mascot, time summary, weather summary, selected market quote summary, four main destinations.
- **Pet:** full-screen character with touch/motion response and mood status.
- **Clock:** large time/date, city/weather card, company logo.
- **Market:** index/stock name, large quote, change/% change, timestamp, code-entry keypad.
- **小跃:** push-to-talk screen, recording/listening/thinking/speaking states, transcript/reply, pending action confirmation, to-do/reminder/note views.

Avoid placing too many details on one screen. The primary interaction must remain usable at arm's length on a 2.16-inch display.

## 6. Development order and acceptance

1. **Board smoke test:** build and flash the untouched official `02_lvgl_demo_v9`; verify AMOLED, touch and stable boot.
2. **BSP baseline:** create a minimal app using the official managed BSP; verify display, touch, RTC, IMU, PMU and audio independently.
3. **UI shell:** implement navigation and all four empty page shells; compile and test touch navigation.
4. **Digital Pet:** implement sprite rendering, state machine, touch/IMU interactions and persistence.
5. **Clock & Weather:** implement RTC/SNTP/timezone, weather gateway, cache and offline display.
6. **Market:** implement keypad/code validation, quote gateway, refresh/cache and stale/delayed labels.
7. **小跃:** implement push-to-talk, upload, ASR/chat/tool proposals, confirmation, local storage, TTS playback.
8. **Reliability/release:** battery, sleep/wake, network failure, API timeout, long-run stability, per-device ID and factory test.

Every milestone must compile and have an explicit hardware test checklist. A passing compile is not equivalent to passing hardware validation.
