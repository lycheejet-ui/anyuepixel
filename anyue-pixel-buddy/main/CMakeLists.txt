idf_component_register(
    SRCS
        "app_main.c"
        "board/board_audio.c"
        "board/board_display.c"
        "board/board_imu.c"
        "board/board_keys.c"
        "board/board_pmu.cpp"
        "board/board_rtc.c"
        "services/api_client.c"
        "services/assistant_ui_adapter.c"
        "services/calendar_logic.c"
        "services/calendar_service.c"
        "services/chat_config.c"
        "services/chat_console.c"
        "services/chat_protocol.c"
        "services/chat_service.c"
        "services/databull_http.c"
        "services/deepseek_client.c"
        "services/json_util.c"
        "services/market_logic.c"
        "services/market_service.c"
        "services/mascot_logic.c"
        "services/pet_state.c"
        "services/power_logic.c"
        "services/power_manager.c"
        "services/settings_store.c"
        "services/showapi_http.c"
        "services/time_sync.c"
        "services/voice_logic.c"
        "services/voice_service.c"
        "services/weather_cities.c"
        "services/weather_logic.c"
        "services/weather_service.c"
        "services/wifi_manager.c"
        "ui/assets/fonts/font_anyue_body_30.c"
        "ui/assets/fonts/font_anyue_cjk_22.c"
        "ui/assets/fonts/font_anyue_label_32.c"
        "ui/assets/fonts/font_anyue_num_56.c"
        "ui/assets/fonts/font_anyue_num_96.c"
        "ui/assets/fonts/font_anyue_sub_24.c"
        "ui/assets/fonts/font_anyue_title_36.c"
        "ui/assets/img_brand_logo.c"
        "ui/assets/pet_anim_data.c"
        "ui/assets/xiaoxiaxia_anim_data.c"
        "ui/ui_fonts.c"
        "ui/ui_gesture.c"
        "ui/ui_gesture_logic.c"
        "ui/ui_hw_baseline.c"
        "ui/ui_market.c"
        "ui/ui_mascot.c"
        "ui/ui_navigation.c"
        "ui/ui_settings.c"
        "ui/ui_shell.c"
        "ui/ui_splash.c"
        "ui/ui_theme.c"
        "ui/ui_voice.c"
        "ui/ui_weather_calendar.c"
        "ui/ui_wifi.c"
    INCLUDE_DIRS
        "."
        "board"
        "services"
        "ui"
        "ui/assets"
        "ui/assets/fonts"
    EMBED_FILES
        "ui/assets/xiaoxiaxia_pack.bin"
)

# 复用 02_lvgl_demo_v9 的做法：规避 LVGL IRAM 属性宏在 GCC 15 下的 section 冲突告警
idf_component_get_property(LVGL_LIB lvgl__lvgl COMPONENT_LIB)
target_compile_options(
    ${LVGL_LIB}
    PRIVATE
        -Wno-attributes
)

# 关机失败回滚的故障注入开关（默认关闭，仅用于验证，禁止进入发布固件）
# 启用方式：idf.py -DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1 build
if(ANYUE_FAULT_INJECT_SHUTDOWN_FAIL)
    message(WARNING "已启用 ANYUE_FAULT_INJECT_SHUTDOWN_FAIL：该固件会模拟关机失败，禁止用于发布")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1)
endif()
