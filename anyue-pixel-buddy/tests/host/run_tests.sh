#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJ_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

CJSON_C="${PROJ_ROOT}/managed_components/espressif__cjson/cJSON/cJSON.c"
if [[ ! -f "${CJSON_C}" ]]; then
    echo "错误: 未找到 ${CJSON_C}，请先在 anyue-pixel-buddy/ 执行 idf.py reconfigure 或 build" >&2
    exit 1
fi

OS_DEF="-D_DEFAULT_SOURCE"
if [[ "$(uname -s)" == "Darwin" ]]; then
    OS_DEF="-D_DARWIN_C_SOURCE"
fi

BIN_RTC="$(mktemp /tmp/anyue_test_rtc.XXXXXX)"
BIN_WEATHER="$(mktemp /tmp/anyue_test_weather.XXXXXX)"
BIN_SHOWAPI="$(mktemp /tmp/anyue_test_showapi.XXXXXX)"
BIN_GESTURE="$(mktemp /tmp/anyue_test_gesture.XXXXXX)"
BIN_MASCOT="$(mktemp /tmp/anyue_test_mascot.XXXXXX)"
BIN_WC3="$(mktemp /tmp/anyue_test_wc3.XXXXXX)"
BIN_MKT4="$(mktemp /tmp/anyue_test_mkt4.XXXXXX)"
BIN_VOI5="$(mktemp /tmp/anyue_test_voi5.XXXXXX)"
BIN_PWR6="$(mktemp /tmp/anyue_test_pwr6.XXXXXX)"
BIN_CHAT="$(mktemp /tmp/anyue_test_chat.XXXXXX)"
BIN_V2="$(mktemp /tmp/anyue_test_v2.XXXXXX)"
trap 'rm -f "${BIN_RTC}" "${BIN_WEATHER}" "${BIN_SHOWAPI}" "${BIN_GESTURE}" "${BIN_MASCOT}" "${BIN_WC3}" "${BIN_MKT4}" "${BIN_VOI5}" "${BIN_PWR6}" "${BIN_CHAT}" "${BIN_V2}"' EXIT

CFLAGS=(-Wall -Wextra -Werror -std=c11 "${OS_DEF}"
    "-I${PROJ_ROOT}/tests/host/stubs"
    "-I${PROJ_ROOT}/main/services"
    "-I${PROJ_ROOT}/main/board"
    "-I${PROJ_ROOT}/managed_components/espressif__cjson/cJSON")

echo "[host-tests] 编译并运行 test_m7_1_rtc..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_m7_1_rtc.c" \
    "${PROJ_ROOT}/main/services/time_sync.c" \
    -o "${BIN_RTC}"
"${BIN_RTC}"

echo "[host-tests] 编译并运行 test_weather_and_rtc..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_weather_and_rtc.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${PROJ_ROOT}/main/services/weather_logic.c" \
    "${PROJ_ROOT}/main/services/time_sync.c" \
    "${CJSON_C}" \
    -lm -lz -o "${BIN_WEATHER}"
"${BIN_WEATHER}"

echo "[host-tests] 编译并运行 test_showapi_weather..."
cc "${CFLAGS[@]}" -DANYUE_HOST_TEST=1 \
    "${PROJ_ROOT}/tests/host/test_showapi_weather.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${PROJ_ROOT}/main/services/weather_cities.c" \
    "${PROJ_ROOT}/main/services/weather_logic.c" \
    "${PROJ_ROOT}/main/services/showapi_http.c" \
    "${CJSON_C}" \
    -lm -lz -o "${BIN_SHOWAPI}"
"${BIN_SHOWAPI}"

echo "[host-tests] 编译并运行 test_ui_gesture_and_nav..."
cc "${CFLAGS[@]}" \
    "-I${PROJ_ROOT}/main/ui" \
    "${PROJ_ROOT}/tests/host/test_ui_gesture_and_nav.c" \
    "${PROJ_ROOT}/main/ui/ui_gesture_logic.c" \
    -o "${BIN_GESTURE}"
"${BIN_GESTURE}"

echo "[host-tests] 编译并运行 test_mascot_pack_and_state..."
cc "${CFLAGS[@]}" \
    "-I${PROJ_ROOT}/main/ui/assets" \
    "-DXIAOXIAXIA_PACK_PATH=\"${PROJ_ROOT}/main/ui/assets/xiaoxiaxia_pack.bin\"" \
    "${PROJ_ROOT}/tests/host/test_mascot_pack_and_state.c" \
    "${PROJ_ROOT}/main/services/mascot_logic.c" \
    "${PROJ_ROOT}/main/ui/assets/xiaoxiaxia_anim_data.c" \
    -lz -o "${BIN_MASCOT}"
"${BIN_MASCOT}"

echo "[host-tests] 编译并运行 test_weather_calendar_stage3..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_weather_calendar_stage3.c" \
    "${PROJ_ROOT}/main/services/calendar_logic.c" \
    "${PROJ_ROOT}/main/services/weather_logic.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${CJSON_C}" \
    -lm -lz -o "${BIN_WC3}"
"${BIN_WC3}"

echo "[host-tests] 编译并运行 test_market_stage4..."
cc "${CFLAGS[@]}" -DANYUE_HOST_TEST=1 \
    "${PROJ_ROOT}/tests/host/test_market_stage4.c" \
    "${PROJ_ROOT}/main/services/market_logic.c" \
    "${PROJ_ROOT}/main/services/databull_http.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${CJSON_C}" \
    -lm -o "${BIN_MKT4}"
"${BIN_MKT4}"

echo "[host-tests] 编译并运行 test_voice_stage5..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_voice_stage5.c" \
    "${PROJ_ROOT}/main/services/voice_logic.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${CJSON_C}" \
    -o "${BIN_VOI5}"
"${BIN_VOI5}"

echo "[host-tests] 编译并运行 test_power_settings_stage6..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_power_settings_stage6.c" \
    "${PROJ_ROOT}/main/services/power_logic.c" \
    -o "${BIN_PWR6}"
"${BIN_PWR6}"

echo "[host-tests] 编译并运行 test_chat_v1..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_chat_v1.c" \
    "${PROJ_ROOT}/main/services/chat_config.c" \
    "${PROJ_ROOT}/main/services/chat_protocol.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${CJSON_C}" \
    -o "${BIN_CHAT}"
"${BIN_CHAT}"

echo "[host-tests] 编译并运行 test_voice_v2..."
cc "${CFLAGS[@]}" \
    "${PROJ_ROOT}/tests/host/test_voice_v2.c" \
    "${PROJ_ROOT}/main/services/asr_protocol.c" \
    "${PROJ_ROOT}/main/services/tts_protocol.c" \
    "${PROJ_ROOT}/main/services/pcm_resample.c" \
    "${PROJ_ROOT}/main/services/sse_parser.c" \
    "${PROJ_ROOT}/main/services/chat_protocol.c" \
    "${PROJ_ROOT}/main/services/chat_config.c" \
    "${PROJ_ROOT}/main/services/json_util.c" \
    "${CJSON_C}" \
    -lm -o "${BIN_V2}"
"${BIN_V2}"

echo "[host-tests] 运行 test_font_pipeline_guard..."
python3 "${PROJ_ROOT}/tests/host/test_font_pipeline_guard.py"

echo "[host-tests] 全部主机侧单元测试通过。"
