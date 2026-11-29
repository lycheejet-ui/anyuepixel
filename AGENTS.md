# ANYUE Pixel Buddy — Project Rules

These rules apply to all AI coding agents working in this repository. Read `PRODUCT_SPEC.md` before implementing or changing application features.

## 1. Product scope

Build **ANYUE Pixel Buddy** for Guangzhou Anyue Information Technology Co., Ltd. The product has exactly four primary applications in V1:

1. **Digital Pet** — pixel-art companion related to 安粤 / 悦先行. The character is a friendly quadcopter–robot hybrid named **小悦 (Xiaoyue)**. Touch and motion interactions, expressions, idle/sleep/wake states, and persistent pet state are required.
2. **Clock & Weather** — time, date, company logo, selected city, current weather and data timestamp. Default city: Guangzhou; allow city configuration. Sync time from SNTP when online and use the board RTC for local timekeeping.
3. **Market** — default instrument is the Shanghai Composite Index (`SSE:000001`). Allow entry of a six-digit security code and resolve the correct exchange/instrument. Show price, absolute/percentage change, market status and quote timestamp.
4. **Voice Assistant “小悦”** — DeepSeek-backed Chinese voice assistant for to-dos, reminders and notes. It shares the 小悦 persona with the Digital Pet. Use push-to-talk in V1; no always-on microphone/wake-word listening.

In addition to the four user applications, V1 **must include a system-level Settings panel and shared Power Manager**. This is not a fifth primary application. It provides Wi-Fi configuration, volume, AMOLED brightness, battery/charging status and estimated remaining runtime, screen timeout (30 seconds to 15 minutes), and physical PWR-key screen off/wake behavior.

**Do not add an Arcade/Game Center or mini-games to V1.** This is a branded utility companion, not a game console. Do not silently expand scope.

## 2. Fixed hardware — do not guess or reassign pins

Board: **Waveshare ESP32-S3-Touch-AMOLED-2.16** (verify purchased SKU/revision against the matching schematic). SoC: ESP32-S3R8, dual-core Xtensa LX7 up to 240 MHz, 8 MB PSRAM, 16 MB NOR Flash. Display: 2.16-inch 480×480 QSPI AMOLED, CO5300. Touch: CST9220. IMU: QMI8658A/C. PMU: AXP2101. RTC: PCF85063ATL. Audio: ES8311 codec + ES7210 microphone ADC / dual microphones. The board supports 2.4 GHz Wi-Fi 802.11 b/g/n and Bluetooth 5 LE.

### Pin map (from the Waveshare product wiki)

| Function | GPIO / connection |
|---|---|
| AMOLED QSPI | SIO0=GPIO4, SIO1=GPIO5, SIO2=GPIO6, SIO3=GPIO7, SCLK=GPIO38, CS=GPIO12, RESET=GPIO39 |
| CST9220 touch | Shared I²C: SCL=GPIO14, SDA=GPIO15; INT=GPIO11; RESET=GPIO40 |
| Shared I²C bus devices | CST9220, AXP2101, QMI8658, PCF85063, ES8311, ES7210; SCL=GPIO14, SDA=GPIO15 |
| QMI8658 interrupts | INT1=GPIO17, INT2=GPIO21 |
| RTC interrupt | GPIO13 |
| Audio I²S | MCLK=GPIO42, BCLK/SCLK=GPIO9, LRCK=GPIO45, speaker data ESP32→ES8311=GPIO8, mic data ES7210→ESP32=GPIO10, amplifier enable=GPIO46 |
| microSD (if used) | CMD/MOSI=GPIO1, CLK=GPIO2, D0/MISO=GPIO3, CS=GPIO41 |
| User key | GPIO18 (active-low; board pull-up) |
| BOOT / download | GPIO0 — do not repurpose |
| PMU/system | GPIO16=SYS_OUT; PWR key is PMU PWRON signal |
| Native USB | GPIO19=USB_N, GPIO20=USB_P — do not repurpose |
| UART0 | GPIO43=TX, GPIO44=RX — preserve for logs/download/debug |

GPIO14/15 are a shared I²C bus. Never create a second driver that reinitializes this bus independently. The physical PWR button is connected to the AXP2101 `PWRON` input; `GPIO16` is `SYS_OUT`, not the PWR button. Read short/long PWR key events through the AXP2101 PMU event/status mechanism exposed by the validated driver/BSP. Do not invent a GPIO mapping for the PWR button. Before implementing PWR-key wake, inspect the schematic and verify whether the PMU IRQ is connected to an ESP32 wake-capable input; if not, design and measure a low-duty polling/light-sleep strategy. Never enter a sleep mode from which the requested PWR-key wake cannot be recovered. Do not change any pin assignment based on another Waveshare board or an online example for a different SKU. If a pin detail is unclear, inspect the exact board schematic and current BSP before coding.

## 3. Toolchain and board support

- Target: `esp32s3`.
- **ESP-IDF baseline: `v6.0.2`**. Waveshare's current repository CI tests its first-party ESP-IDF examples with `v5.5.5` and `v6.0.2`; use 6.0.2 for this project. Do not silently build with 6.1.x or upgrade the baseline.
- Language: C/C++ (ESP-IDF + FreeRTOS).
- UI: use the LVGL v9 version resolved by the board BSP/example. Do not independently override LVGL or mix LVGL major versions.
- Managed board component: `waveshare/esp32_s3_touch_amoled_2_16` version range `^2.0.1`.
- Reuse the official Waveshare board component and example initialization for display, touch, PMU, RTC, IMU and audio. Do not replace working drivers or invent BSP function names; inspect the installed component headers and the example source before calling an API.
- Add the board dependency through ESP-IDF Component Manager (`idf_component.yml`) using the declared component name/version. Keep dependency versions reproducible and commit the dependency lock file when generated.
- Keep the Waveshare source repository as a reference/submodule or documented local checkout; do not modify vendor example files as the product application. Copy/reuse only what the license and project structure permit, and document copied files.

## 4. Required build and flash commands

Run commands from the ESP-IDF example/project directory containing the top-level `CMakeLists.txt` (not merely the parent workspace folder).

```bash
idf.py set-target esp32s3   # once when initializing a new build directory
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

Replace the serial port with the actual device found using `ls /dev/cu.*`. For the known Waveshare display baseline, first build and flash `examples/esp-idf/02_lvgl_demo_v9` unchanged. Then build the product project. Do not run `erase-flash`, change partition tables, or remove recovery/factory firmware without explaining the impact and obtaining approval.

## 5. Architecture rules

- Keep board support, display/touch, sensors, network, audio, storage, power, system settings UI and each application module separate.
- Implement a system-level Settings panel (opened from the home/status UI) and a shared Power Manager. Settings are not a fifth primary app and must be available from all four apps.
- Settings V1: Wi-Fi scan/select/connect/disconnect/forget and password entry; volume and mute; AMOLED brightness; battery percentage, charging state and battery voltage; estimated remaining runtime; screen timeout options 30s/1m/2m/3m/5m/10m/15m (default 1m); PWR-key screen off/wake.
- Store Wi-Fi credentials and user settings in NVS; never print passwords or secrets to logs. Persist brightness, volume, mute and timeout settings. Do not store credentials in source control or firmware defaults.
- Use the AXP2101 E-Gauge fuel-gauge percentage (register/API exposed by the validated driver) as the primary battery SOC source, and expose charging/input status and battery voltage where supported. The AXP2101 datasheet describes an E-Gauge with OCV/coulomb-counting/calibration and an SOC percentage output; calibrate/configure it for the actual supplied battery. Do not substitute a naïve voltage-only percentage when E-Gauge data is available.
- Remaining-runtime display is a software estimate, not a PMU-provided guaranteed countdown. Estimate it from filtered recent SOC consumption / usage history, account for active modes (screen brightness, Wi-Fi, audio), and show “正在估算” until enough valid history exists. Mark the result approximate; do not promise a fixed runtime from nominal 1000mAh alone.
- Distinguish display-off, ESP32 light-sleep, and AXP2101 full power-off. Screen timeout turns off the AMOLED and reduces unnecessary activity; it must not silently shut down the whole device. A short PWR-key event should toggle display off/wake; the AXP2101 long-press hardware power-off behavior remains a separate full shutdown. Validate short-press event detection and wake on the actual board before relying on it. If short press cannot be detected while the MCU sleeps, use a verified PMU event/polling strategy or the GPIO18 user key as a documented fallback. Do not repurpose GPIO16 as the PWR key.
- Keep all LVGL calls in the UI task or behind the BSP/LVGL port's documented lock. Other FreeRTOS tasks communicate with UI through queues/events; never update LVGL widgets from arbitrary tasks.
- Network requests must be asynchronous/non-blocking relative to the UI. Set connection/request timeouts, retry with backoff, and show offline/stale states.
- All Wi-Fi and HTTP work runs in background tasks (`wifi_manager`, `api_client`). Never call `esp_wifi_*`, `api_client_get/post` or any blocking socket API from the LVGL/UI task; the UI only posts commands and reads snapshots.
- Wi-Fi credentials are stored by ESP-IDF in NVS (`WIFI_STORAGE_FLASH`). Never log a password or dump the stored config; log the SSID only.
- `api_client` refuses any base URL that is not `https://` and validates the server certificate with the ESP-IDF CA bundle. Do not add a plaintext fallback or disable verification for debugging in committed code.
- Time is kept by the PCF85063 RTC and corrected by SNTP; a successful sync writes local time back to the RTC. Default timezone is `CST-8` (Asia/Shanghai). Do not assume the clock is valid before the first sync — check `time_sync_is_valid()`.
- The device talks only to our own gateway. Provider keys, tokens and certificates stay server-side; the backend contract is `BACKEND_API.md` and `services/api_contract.h`. Any change to an endpoint or field requires updating both.
- Use PSRAM for large graphics/audio buffers where appropriate; verify DMA-capability requirements before placing DMA buffers in PSRAM. Avoid full-screen double buffering unless measured memory permits it.
- NVS is for settings and small state. Do not write Flash for every frame, sensor sample, clock tick or voice partial. Batch/persist task, reminder, note and pet-state changes safely; use a suitable filesystem/data partition if needed.
- Use the PCF85063 RTC plus SNTP synchronization. Do not assume the RTC retains time through total power loss until backup-power behavior is tested on the actual board/battery SKU.
- On entering display-off, stop UI animations, disable/mute the audio amplifier when idle, reduce display/panel and radio activity, and select a measured low-power state. Keep required RTC/reminder behavior intact. Suspend screen timeout while recording or playing an assistant response.
- V1 is offline-first for pet and local records. Wi-Fi is needed only for weather, market data, SNTP and voice services.

## 6. Brand assets, mascot and boot animation

The character is **小悦 (Xiaoyue)**. One name covers the pixel mascot in the Digital Pet app, the voice-assistant persona, and the brand animation. The former working names “安小巡” (robot) and “小跃” (assistant) are **retired** — do not reintroduce them in code, UI strings, asset filenames or documentation.

Visual assets live at the repository root and are the single source of truth:

| Path | Contents | Use |
|---|---|---|
| `xiaoyue_pack/` | 49 frames across 13 animation sets (idle, blink, walk, scan, happy, curious, surprised, sleepy, wake-up, low-battery, found, route, done), 48×48 native and 480×480 10× frames, sprite sheet (8 columns) + timing JSON, scene backgrounds, generator script | Digital Pet rendering |
| `logo_anim_pack/` | 480×480 @25fps boot (4.0 s / 100 frames) and shutdown (3.6 s / 90 frames), light + dark, PNG frame sequences, MP4/GIF previews, static logo, layered logo, generator script | Boot/shutdown screen, splash, standby cover |

Rules:

- Render the mascot with **nearest-neighbour scaling only**. Never enable bilinear filtering or anti-aliasing on mascot images; the pack is authored for integer 10× scaling from 48×48 to 480×480.
- Take animation timing from `xiaoyue_pack/spritesheet.json`. Do not hardcode frame counts or durations that contradict the pack. Frame IDs for two sets contain hyphens (`wake-up_*`, `low-battery_*`) — treat IDs as opaque strings and map them to valid C identifiers in code.
- The pet renders from **one ARGB8888 sprite sheet** (`ui/assets/xiaoyue_sheet.bin`) embedded through CMake `EMBED_FILES`; the frame is selected with `lv_image_set_offset_x/y`. Never expand the sheet into a C array — it would add ~3 MB of source and slow every build. Regenerate with `tools/gen_pet_assets.py`.
- Always scale the pet by an **integer factor** with `lv_image_set_antialias(obj, false)`. Non-integer or filtered scaling destroys pixel-art edges.
- Pet progress (interaction count, mood, level) is persisted by `services/pet_state` with batched NVS writes at most every 30 s, executed on a dedicated low-priority task. Never write flash per animation frame, and never call an NVS commit from the LVGL task.
- Shake detection samples the QMI8658 at 10 Hz on the shared I²C bus. Do not raise the rate without measuring bus contention against the PMU/RTC polling.
- Do not decode GIF or MP4 on the device. Use the PNG frame sequences, or pre-convert to a device-suitable format at build time.
- **The boot/shutdown animation is implemented procedurally with LVGL, not as a frame sequence.** `tools/gen_brand_assets.py` splits the original logo bitmap into four A8 masks (「悦」「先」「行」 and the red arc) plus a highlight strip — 52 KB in flash — and `ui_splash.c` drives them with `lv_anim`. One raw 480×480 RGB565 frame is ~450 KB, so the 100-frame boot sequence as bitmaps would need ~45 MB, far beyond the 16 MB flash / 8 MB app partition. Do not replace this with a frame sequence without measuring.
- A8 masks are single-colour and **must be painted through `image_recolor`**. Never hand-edit the generated `.c`; change `logo_anim_pack` and re-run the generator, which exits non-zero if any visible pixel is left uncovered.
- Never use `opa_layered` on a full-screen object to fade: it allocates a ~460 KB layer buffer. Fade per-object `image_opa` and the backdrop's `bg_opa` / `bg_color` instead.
- LVGL 9 removes any existing animation sharing the same object and `exec_cb` when a new one starts (`lv_anim.c: remove_concurrent_anims`). Never schedule a fade-out with the same `exec_cb` as a still-running fade-in on the same object — chain it from the fade-in's completion callback.
- Keep the shutdown animation's last frame black and the boot animation's first frame black so they join cleanly with panel power-off and power-on.
- Commit asset files as-is. Do not re-encode or resample them in place; regenerate from the bundled scripts (`xiaoyue_pack/xiaoyue_generate.py`, `logo_anim_pack/logo_anim.py`) when the design changes.
- Brand palette: shell `#A8DCEC` / `#F2FBFF` / `#6FB3CE`, outline `#1B2F40`, screen `#12283A`, antenna `#FFB84D`, blush `#FF9DB8`, eyes `#6CF5C2` / `#FFC24D` / `#7CC4FF`; dark background `#0B1620`, mint highlight `#7CFFD6`.

## 7. Network and API security rules

- Do not put DeepSeek keys, weather credentials, market-data credentials, private certificates or backend secrets in firmware, source control, NVS defaults or binary assets.
- Use a small HTTPS backend/API gateway for weather, market quotes and DeepSeek ASR/LLM/TTS. The ESP32 should call only our normalized backend API; provider credentials remain server-side.
- Market data must come from a provider whose licence permits the intended display/redistribution. Do not use undocumented scraping endpoints as the production data source. If only delayed data is licensed, label it as delayed and show the quote timestamp; never call it real-time.
- Weather provider must permit commercial/promotional use. Open-Meteo's free endpoint is for non-commercial use; it may be used for development tests only unless a suitable commercial licence is obtained. Provide attribution where required.
- Validate all server responses and model-generated actions on the device. The LLM must never directly execute arbitrary device commands.
- For assistant actions, use an explicit allowlist (`todo_create/list/complete`, `reminder_create/list/cancel`, `note_create/list/delete`). Confirm destructive actions and ambiguous dates/times with the user before committing.
- No credentials in Git. Use a server-side secret store and per-device identifiers/rate limits. Do not log raw private voice recordings or note contents by default.

## 8. AI-agent workflow and code quality

1. Before coding, inspect the current Waveshare example, BSP headers, `idf_component.yml`, schematic and project tree. Report exact files/APIs to reuse.
2. Work one milestone at a time. Do not generate the entire firmware in one pass.
3. Before editing, state the intended files and the implementation plan. Do not change hardware pins, component versions, partition layout or working BSP code without evidence and explicit approval.
4. After each change, run `idf.py build`; fix all compile errors before claiming success. A successful build is not proof of hardware correctness: provide a physical test checklist.
5. Do not fabricate successful builds, test results, sensor values, weather values, market quotes or company credentials.
6. Keep comments and user-facing UI in Simplified Chinese by default; use English identifiers in code.
7. Preserve a working baseline. Commit or tag each known-good milestone before larger changes.
8. Do not add games to V1. Keep the four applications in Section 1 as the product scope.

## 9. Authoritative references

- Product wiki / hardware pin map: https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/
- Factory Settings app reference (Wi-Fi, brightness, volume, battery ADC voltage): https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.16/Instructions-For-Use
- AXP2101 datasheet (E-Gauge, PWRON key events, sleep/wakeup): https://files.waveshare.com/wiki/common/X-power-AXP2101_SWcharge_V1.0.pdf
- Official source and examples: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.16
- Component compatibility: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.16/blob/main/docs/components.md
- ESP-IDF examples: `examples/esp-idf/` in the official repository.
- First display smoke test: `examples/esp-idf/02_lvgl_demo_v9`.
