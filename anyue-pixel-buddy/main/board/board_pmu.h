#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief AXP2101 电源管理状态快照
 */
typedef struct {
    bool ready;
    bool batt_connected;
    bool charging;
    bool vbus_in;
    int soc_percent;    /*!< E-Gauge 电量百分比 (0~100)，未连接电池为 -1 */
    uint16_t batt_mv;   /*!< 电池电压 (mV) */
    uint16_t vbus_mv;   /*!< USB VBUS 电压 (mV) */
    uint16_t sys_mv;    /*!< 系统轨电压 (mV) */
    float temp_c;       /*!< PMU 内部温度 (°C) */
} board_pmu_status_t;

/**
 * @brief AXP2101 PWRON 物理电源键事件
 */
typedef enum {
    BOARD_PMU_KEY_NONE = 0,
    BOARD_PMU_KEY_SHORT_PRESS,
    BOARD_PMU_KEY_LONG_PRESS,
} board_pmu_key_event_t;

/**
 * @brief 初始化 AXP2101 PMU（挂载于 BSP 共享 I2C1 总线 0x34）
 *
 * @return esp_err_t ESP_OK 表示初始化成功
 */
esp_err_t board_pmu_init(void);

/**
 * @brief 检查 PMU 是否就绪
 */
bool board_pmu_is_ready(void);

/**
 * @brief 读取 AXP2101 E-Gauge 电量、电压与充放电状态
 *
 * @param[out] out 状态输出结构体
 * @return esp_err_t ESP_OK 表示读取成功
 */
esp_err_t board_pmu_read_status(board_pmu_status_t *out);

/**
 * @brief 轮询并清除 AXP2101 中断寄存器中的 PWRON 按键事件
 *
 * @note 原理图核实 AXP_IRQ 未连接至 ESP32 GPIO，因此需由电源任务低频轮询
 * @return board_pmu_key_event_t 检测到的按键事件
 */
board_pmu_key_event_t board_pmu_poll_key_event(void);

/**
 * @brief 通过 AXP2101 执行系统软件关机（关闭除 VRTC 外的全部电源通道）
 *
 * @return esp_err_t ESP_OK 表示已发送关机指令
 */
esp_err_t board_pmu_shutdown(void);

#ifdef __cplusplus
}
#endif
