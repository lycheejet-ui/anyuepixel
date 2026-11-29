#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief QMI8658 六轴姿态采样数据
 */
typedef struct {
    bool ready;
    float accel_x;  /*!< m/s^2 */
    float accel_y;  /*!< m/s^2 */
    float accel_z;  /*!< m/s^2 */
    float gyro_x;   /*!< deg/s */
    float gyro_y;   /*!< deg/s */
    float gyro_z;   /*!< deg/s */
} board_imu_sample_t;

/**
 * @brief 初始化 QMI8658 六轴 IMU（挂载于 BSP 共享 I2C1 总线 0x6B）
 *
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t board_imu_init(void);

/**
 * @brief 检查 IMU 是否就绪
 */
bool board_imu_is_ready(void);

/**
 * @brief 读取一次 QMI8658 加速度与陀螺仪数据
 *
 * @param[out] out 采样结果结构体
 * @return esp_err_t ESP_OK 表示读取成功
 */
esp_err_t board_imu_read(board_imu_sample_t *out);

#ifdef __cplusplus
}
#endif
