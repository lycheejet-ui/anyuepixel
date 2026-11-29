#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "board_pmu.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 系统电源运行状态（区别息屏与 AXP2101 长按彻底断电）
 */
typedef enum {
    POWER_STATE_ACTIVE = 0,
    POWER_STATE_DISPLAY_OFF,
} power_state_t;

/**
 * @brief 剩余续航估算状态
 */
typedef enum {
    POWER_RUNTIME_ESTIMATING = 0, /*!< 采样窗口不足、刚开机或充放电切换中 */
    POWER_RUNTIME_CHARGING,       /*!< 正在充电 */
    POWER_RUNTIME_VALID,          /*!< 具备足够历史采样，est_minutes 为近似估算值 */
} power_runtime_state_t;

/**
 * @brief 共享电源管理快照（供状态栏、设置面板及各应用读取）
 */
typedef struct {
    power_state_t state;
    board_pmu_status_t pmu;
    power_runtime_state_t runtime_state;
    uint32_t est_minutes;
    uint8_t brightness;
    uint8_t volume;
    bool muted;
    uint16_t screen_timeout_sec;
} power_snapshot_t;

/**
 * @brief 初始化共享电源管理服务并启动低占空比轮询任务
 */
esp_err_t power_manager_init(void);

/**
 * @brief 获取当前电源与设置快照（线程安全，不持有 I2C/LVGL 锁）
 */
void power_manager_get_snapshot(power_snapshot_t *out);

/**
 * @brief 通知用户交互活动，重置自动息屏计时器
 */
void power_manager_notify_activity(void);

/**
 * @brief 在录音、音频播放或重要确认期间挂起/恢复自动息屏超时
 */
void power_manager_set_timeout_inhibited(bool inhibited);

/**
 * @brief 切换显示开/关状态（ACTIVE <-> DISPLAY_OFF）
 */
void power_manager_toggle_display(void);

/**
 * @brief 立即进入息屏状态（供设置面板“Screen Off Now”测试）
 */
void power_manager_enter_display_off(void);

/**
 * @brief 请求播放关机渐隐画面并执行系统关机（供设置面板或长按电源键触发）
 */
void power_manager_request_shutdown(void);

/**
 * @brief 设置亮度（10~100），立即应用到显示屏并可选持久化到 NVS
 */
esp_err_t power_manager_set_brightness(uint8_t brightness, bool persist);

/**
 * @brief 设置主音量（0~100），立即应用到音频并可选持久化到 NVS
 */
esp_err_t power_manager_set_volume(uint8_t volume, bool persist);

/**
 * @brief 设置静音开关，立即应用到音频并持久化到 NVS
 */
esp_err_t power_manager_set_mute(bool muted);

/**
 * @brief 设置自动息屏超时档位（30/60/120/180/300/600/900 秒）并持久化
 */
esp_err_t power_manager_set_timeout_sec(uint16_t timeout_sec);

#ifdef __cplusplus
}
#endif
