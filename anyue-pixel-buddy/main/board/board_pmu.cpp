#include "board_pmu.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

static const char *TAG = "board_pmu";
static const int PMU_I2C_TIMEOUT_MS = 200;

static i2c_master_dev_handle_t s_pmu_dev = NULL;
static SemaphoreHandle_t s_pmu_mutex = NULL;
static XPowersPMU s_pmu;
static bool s_pmu_ready = false;

static int pmu_i2c_read(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data, uint8_t len)
{
    (void)dev_addr;
    if (s_pmu_dev == NULL || data == NULL || len == 0) {
        return -1;
    }
    esp_err_t ret = i2c_master_transmit_receive(s_pmu_dev, &reg_addr, 1, data, len, PMU_I2C_TIMEOUT_MS);
    return (ret == ESP_OK) ? 0 : -1;
}

static int pmu_i2c_write(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data, uint8_t len)
{
    (void)dev_addr;
    if (s_pmu_dev == NULL || len > 32 || (len > 0 && data == NULL)) {
        return -1;
    }
    uint8_t buf[33];
    buf[0] = reg_addr;
    if (len > 0) {
        memcpy(&buf[1], data, len);
    }
    esp_err_t ret = i2c_master_transmit(s_pmu_dev, buf, (size_t)len + 1U, PMU_I2C_TIMEOUT_MS);
    return (ret == ESP_OK) ? 0 : -1;
}

esp_err_t board_pmu_init(void)
{
    if (s_pmu_ready) {
        return ESP_OK;
    }

    if (s_pmu_mutex == NULL) {
        s_pmu_mutex = xSemaphoreCreateMutex();
        if (s_pmu_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    // 复用 BSP 共享 I2C1 总线 (SCL=GPIO14, SDA=GPIO15)，禁止新建独立驱动
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "获取 BSP 共享 I2C 句柄失败");
        return ESP_FAIL;
    }

    if (s_pmu_dev == NULL) {
        i2c_device_config_t dev_cfg = {};
        dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        dev_cfg.device_address = AXP2101_SLAVE_ADDRESS;
        dev_cfg.scl_speed_hz = CONFIG_BSP_I2C_CLK_SPEED_HZ;
        esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &s_pmu_dev);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "添加 AXP2101 I2C 设备失败: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    xSemaphoreTake(s_pmu_mutex, portMAX_DELAY);

    if (!s_pmu.begin(AXP2101_SLAVE_ADDRESS, pmu_i2c_read, pmu_i2c_write)) {
        xSemaphoreGive(s_pmu_mutex);
        ESP_LOGE(TAG, "AXP2101 初始化握手失败");
        return ESP_FAIL;
    }

    // 启用电量计与 ADC 电压/温度测量，并关闭无热敏电阻板卡的 TS 检测以保证正常充电
    s_pmu.enableBattDetection();
    s_pmu.enableBattVoltageMeasure();
    s_pmu.enableVbusVoltageMeasure();
    s_pmu.enableSystemVoltageMeasure();
    s_pmu.enableTemperatureMeasure();
    s_pmu.disableTSPinMeasure();

    // 保留物理长按关机能力（SYSTEM_POWER_OFF），设 6s 硬件兜底超时以便先播完软件关机隐去动画
    s_pmu.enableLongPressShutdown();
    s_pmu.setLongPressPowerOFF();
    s_pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_6S);

    // 配置电源按键与充放电相关 IRQ 状态位（供软件轮询）
    s_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    s_pmu.clearIrqStatus();
    s_pmu.enableIRQ(
        XPOWERS_AXP2101_PKEY_SHORT_IRQ |
        XPOWERS_AXP2101_PKEY_LONG_IRQ |
        XPOWERS_AXP2101_VBUS_INSERT_IRQ |
        XPOWERS_AXP2101_VBUS_REMOVE_IRQ |
        XPOWERS_AXP2101_BAT_INSERT_IRQ |
        XPOWERS_AXP2101_BAT_REMOVE_IRQ |
        XPOWERS_AXP2101_BAT_CHG_START_IRQ |
        XPOWERS_AXP2101_BAT_CHG_DONE_IRQ
    );

    s_pmu_ready = true;
    int init_soc = s_pmu.getBatteryPercent();
    uint16_t init_mv = s_pmu.getBattVoltage();
    xSemaphoreGive(s_pmu_mutex);

    ESP_LOGI(TAG, "AXP2101 就绪: SOC=%d%%, VBAT=%umV", init_soc, (unsigned)init_mv);
    return ESP_OK;
}

bool board_pmu_is_ready(void)
{
    return s_pmu_ready;
}

esp_err_t board_pmu_read_status(board_pmu_status_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->soc_percent = -1;

    if (!s_pmu_ready || s_pmu_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_pmu_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    out->ready = true;
    out->batt_connected = s_pmu.isBatteryConnect();
    out->charging = s_pmu.isCharging();
    out->vbus_in = s_pmu.isVbusIn();
    out->soc_percent = out->batt_connected ? s_pmu.getBatteryPercent() : -1;
    out->batt_mv = out->batt_connected ? s_pmu.getBattVoltage() : 0;
    out->vbus_mv = s_pmu.getVbusVoltage();
    out->sys_mv = s_pmu.getSystemVoltage();
    out->temp_c = s_pmu.getTemperature();

    xSemaphoreGive(s_pmu_mutex);
    return ESP_OK;
}

board_pmu_key_event_t board_pmu_poll_key_event(void)
{
    if (!s_pmu_ready || s_pmu_mutex == NULL) {
        return BOARD_PMU_KEY_NONE;
    }

    if (xSemaphoreTake(s_pmu_mutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        return BOARD_PMU_KEY_NONE;
    }

    s_pmu.getIrqStatus();
    board_pmu_key_event_t evt = BOARD_PMU_KEY_NONE;
    if (s_pmu.isPekeyShortPressIrq()) {
        evt = BOARD_PMU_KEY_SHORT_PRESS;
    } else if (s_pmu.isPekeyLongPressIrq()) {
        evt = BOARD_PMU_KEY_LONG_PRESS;
    }
    s_pmu.clearIrqStatus();

    xSemaphoreGive(s_pmu_mutex);
    return evt;
}

esp_err_t board_pmu_shutdown(void)
{
    if (!s_pmu_ready || s_pmu_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

#ifdef ANYUE_FAULT_INJECT_SHUTDOWN_FAIL
    // 仅用于验证关机失败回滚的故障注入，默认不参与编译。
    // 通过 -DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1 构建，禁止用于发布固件。
    ESP_LOGW(TAG, "故障注入：模拟 PMU 关机失败");
    return ESP_ERR_TIMEOUT;
#endif

    if (xSemaphoreTake(s_pmu_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGI(TAG, "发送 AXP2101 系统关机指令");
    s_pmu.shutdown();
    xSemaphoreGive(s_pmu_mutex);
    return ESP_OK;
}
