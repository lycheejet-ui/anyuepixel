idf_component_register(
    SRCS
        "app_main.c"
        "board/board_audio.c"
        "board/board_display.c"
        "board/board_imu.c"
        "board/board_keys.c"
        "board/board_pmu.cpp"
        "board/board_rtc.c"
        "services/power_manager.c"
        "services/settings_store.c"
        "ui/assets/img_company_logo.c"
        "ui/ui_hw_baseline.c"
        "ui/ui_settings.c"
        "ui/ui_splash.c"
    INCLUDE_DIRS
        "."
        "board"
        "services"
        "ui"
        "ui/assets"
)

# 复用 02_lvgl_demo_v9 的做法：规避 LVGL IRAM 属性宏在 GCC 15 下的 section 冲突告警
idf_component_get_property(LVGL_LIB lvgl__lvgl COMPONENT_LIB)
target_compile_options(
    ${LVGL_LIB}
    PRIVATE
        -Wno-attributes
)
