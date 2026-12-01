#include "board_rtc.h"
#include <string.h>
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"

static const char *TAG = "board_rtc";

#define PCF85063_I2C_ADDR       0x51
#define PCF85063_REG_CTRL1      0x00
#define PCF85063_REG_SEC        0x04
#define PCF85063_CTRL1_STOP     (1U << 5)
#define PCF85063_CTRL1_12_24    (1U << 1)
#define RTC_I2C_TIMEOUT_MS      200

static i2c_master_dev_handle_t s_rtc_dev = NULL;
static bool s_rtc_ready = false;

static bool bcd_to_dec_checked(uint8_t bcd, uint8_t min_val, uint8_t max_val, uint8_t *out)
{
    uint8_t hi = (uint8_t)(bcd >> 4);
    uint8_t lo = (uint8_t)(bcd & 0x0FU);
    if (hi > 9U || lo > 9U) {
        return false;
    }
    uint8_t val = (uint8_t)(hi * 10U + lo);
    if (val < min_val || val > max_val) {
        return false;
    }
    *out = val;
    return true;
}

static uint8_t bcd_to_dec(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) * 10U) + (bcd & 0x0FU));
}

static uint8_t dec_to_bcd(uint8_t dec)
{
    return (uint8_t)(((dec / 10U) << 4) | (dec % 10U));
}

esp_err_t board_rtc_init(void)
{
    if (s_rtc_ready) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "获取 BSP 共享 I2C 句柄失败");
        return ESP_FAIL;
    }

    if (s_rtc_dev == NULL) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = PCF85063_I2C_ADDR,
            .scl_speed_hz = CONFIG_BSP_I2C_CLK_SPEED_HZ,
        };
        esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &s_rtc_dev);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "添加 PCF85063 I2C 设备失败: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    uint8_t reg = PCF85063_REG_CTRL1;
    uint8_t ctrl1 = 0;
    esp_err_t ret = i2c_master_transmit_receive(s_rtc_dev, &reg, 1, &ctrl1, 1, RTC_I2C_TIMEOUT_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "读取 PCF85063 CTRL1 失败: %s", esp_err_to_name(ret));
        return ret;
    }

    // 确保处于 24 小时制且未停振
    uint8_t new_ctrl1 = (uint8_t)(ctrl1 & ~(PCF85063_CTRL1_STOP | PCF85063_CTRL1_12_24));
    if (new_ctrl1 != ctrl1) {
        uint8_t tx[2] = { PCF85063_REG_CTRL1, new_ctrl1 };
        ret = i2c_master_transmit(s_rtc_dev, tx, sizeof(tx), RTC_I2C_TIMEOUT_MS);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "配置 PCF85063 CTRL1 失败: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    s_rtc_ready = true;
    struct tm tm_now = {0};
    bool integrity_ok = false;
    if (board_rtc_get_time(&tm_now, &integrity_ok) == ESP_OK) {
        ESP_LOGI(TAG, "PCF85063 就绪 (%04d-%02d-%02d %02d:%02d:%02d, integrity=%s)",
                 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                 tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec,
                 integrity_ok ? "OK" : "UNSET");
    }
    return ESP_OK;
}

bool board_rtc_is_ready(void)
{
    return s_rtc_ready;
}

esp_err_t board_rtc_get_time(struct tm *out_tm, bool *out_integrity_ok)
{
    if (out_tm == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_rtc_ready || s_rtc_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t reg = PCF85063_REG_SEC;
    uint8_t raw[7] = {0};
    esp_err_t ret = i2c_master_transmit_receive(s_rtc_dev, &reg, 1, raw, sizeof(raw), RTC_I2C_TIMEOUT_MS);
    if (ret != ESP_OK) {
        return ret;
    }

    uint8_t sec = 0, min = 0, hour = 0, mday = 0, mon = 0, year = 0;
    bool bcd_ok = bcd_to_dec_checked(raw[0] & 0x7FU, 0U, 59U, &sec) &&
                  bcd_to_dec_checked(raw[1] & 0x7FU, 0U, 59U, &min) &&
                  bcd_to_dec_checked(raw[2] & 0x3FU, 0U, 23U, &hour) &&
                  bcd_to_dec_checked(raw[3] & 0x3FU, 1U, 31U, &mday) &&
                  bcd_to_dec_checked(raw[5] & 0x1FU, 1U, 12U, &mon) &&
                  bcd_to_dec_checked(raw[6], 0U, 99U, &year);

    bool integrity_ok = ((raw[0] & 0x80U) == 0U) && bcd_ok;
    if (out_integrity_ok != NULL) {
        *out_integrity_ok = integrity_ok;
    }

    memset(out_tm, 0, sizeof(*out_tm));
    out_tm->tm_sec = (int)sec;
    out_tm->tm_min = (int)min;
    out_tm->tm_hour = (int)hour;
    out_tm->tm_mday = (int)mday;
    out_tm->tm_wday = bcd_to_dec(raw[4] & 0x07U);
    out_tm->tm_mon = (mon > 0U) ? (int)(mon - 1U) : 0;
    out_tm->tm_year = (int)year + 100; // 2000 + YY - 1900

    return ESP_OK;
}

esp_err_t board_rtc_set_time(const struct tm *in_tm)
{
    if (in_tm == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_rtc_ready || s_rtc_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int year_2000 = in_tm->tm_year + 1900 - 2000;
    if (year_2000 < 0 || year_2000 > 99) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t tx[8];
    tx[0] = PCF85063_REG_SEC;
    tx[1] = (uint8_t)(dec_to_bcd((uint8_t)in_tm->tm_sec) & 0x7FU); // 清零 OS 标志位
    tx[2] = dec_to_bcd((uint8_t)in_tm->tm_min);
    tx[3] = dec_to_bcd((uint8_t)in_tm->tm_hour);
    tx[4] = dec_to_bcd((uint8_t)in_tm->tm_mday);
    tx[5] = dec_to_bcd((uint8_t)(in_tm->tm_wday & 0x07));
    tx[6] = dec_to_bcd((uint8_t)(in_tm->tm_mon + 1));
    tx[7] = dec_to_bcd((uint8_t)year_2000);

    return i2c_master_transmit(s_rtc_dev, tx, sizeof(tx), RTC_I2C_TIMEOUT_MS);
}
