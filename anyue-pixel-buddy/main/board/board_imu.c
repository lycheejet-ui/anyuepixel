#include "board_imu.h"
#include <string.h>
#include "esp_log.h"
#include "bsp/esp-bsp.h"

/*
 * qmi8658.h 无条件定义了 M_PI，而 IDF v6 picolibc math.h 也会定义该宏，
 * 参照官方 04_Immersive_block 在包含前清理宏冲突。
 */
#ifdef M_PI
#undef M_PI
#endif
#include "qmi8658.h"

static const char *TAG = "board_imu";

static qmi8658_dev_t s_imu_dev;
static bool s_imu_ready = false;

esp_err_t board_imu_init(void)
{
    if (s_imu_ready) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "获取 BSP 共享 I2C 句柄失败");
        return ESP_FAIL;
    }

    esp_err_t ret = qmi8658_init(&s_imu_dev, bus, QMI8658_ADDRESS_HIGH);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "QMI8658 初始化失败: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_ERROR_CHECK_WITHOUT_ABORT(qmi8658_set_accel_range(&s_imu_dev, QMI8658_ACCEL_RANGE_8G));
    ESP_ERROR_CHECK_WITHOUT_ABORT(qmi8658_set_accel_odr(&s_imu_dev, QMI8658_ACCEL_ODR_500HZ));
    qmi8658_set_accel_unit_mps2(&s_imu_dev, true);
    ESP_ERROR_CHECK_WITHOUT_ABORT(qmi8658_write_register(&s_imu_dev, QMI8658_CTRL5, 0x03));

    s_imu_ready = true;
    ESP_LOGI(TAG, "QMI8658 六轴 IMU 就绪 (0x%02X)", QMI8658_ADDRESS_HIGH);
    return ESP_OK;
}

bool board_imu_is_ready(void)
{
    return s_imu_ready;
}

esp_err_t board_imu_read(board_imu_sample_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!s_imu_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    qmi8658_data_t data = {0};
    esp_err_t ret = qmi8658_read_sensor_data(&s_imu_dev, &data);
    if (ret != ESP_OK) {
        return ret;
    }

    out->ready = true;
    out->accel_x = data.accelX;
    out->accel_y = data.accelY;
    out->accel_z = data.accelZ;
    out->gyro_x = data.gyroX;
    out->gyro_y = data.gyroY;
    out->gyro_z = data.gyroZ;
    return ESP_OK;
}
