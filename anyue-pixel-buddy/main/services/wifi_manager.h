#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_MGR_SSID_MAX       33
#define WIFI_MGR_PASS_MAX       65
#define WIFI_MGR_IP_MAX         16
#define WIFI_MGR_AP_MAX         16
#define WIFI_MGR_ERR_MAX        48

/**
 * @brief Wi-Fi 连接状态机
 */
typedef enum {
    WIFI_MGR_STATE_UNINIT = 0,   /*!< 未初始化 */
    WIFI_MGR_STATE_IDLE,         /*!< 已就绪，未连接 */
    WIFI_MGR_STATE_SCANNING,     /*!< 扫描中 */
    WIFI_MGR_STATE_CONNECTING,   /*!< 正在关联或等待 DHCP */
    WIFI_MGR_STATE_CONNECTED,    /*!< 已连接并取得 IP */
    WIFI_MGR_STATE_RECONNECTING, /*!< 异常断开后的自动重连等待 */
    WIFI_MGR_STATE_DISABLED,     /*!< 已关闭无线网络 */
} wifi_mgr_state_t;

/**
 * @brief 连接状态快照
 */
typedef struct {
    wifi_mgr_state_t state;
    bool enabled;                /*!< Wi-Fi 射频是否已开启 */
    bool connected;              /*!< 是否已取得 IP */
    bool has_saved_config;       /*!< NVS 中是否存有凭据 */
    char ssid[WIFI_MGR_SSID_MAX];
    char ip[WIFI_MGR_IP_MAX];
    int8_t rssi;
    uint8_t retry_count;         /*!< 当前重连尝试次数 */
    char last_error[WIFI_MGR_ERR_MAX];
} wifi_mgr_status_t;

/**
 * @brief 扫描到的接入点
 */
typedef struct {
    char ssid[WIFI_MGR_SSID_MAX];
    int8_t rssi;
    bool secure;
} wifi_mgr_ap_t;

/**
 * @brief 初始化 Wi-Fi（STA 模式、事件注册、自动连接已保存网络）
 *
 * 非阻塞；初始化完成后由后台任务处理扫描与连接命令。
 */
esp_err_t wifi_manager_init(void);

/**
 * @brief 网络栈是否已初始化完成
 */
bool wifi_manager_is_ready(void);

/**
 * @brief 读取连接状态快照（线程安全）
 */
void wifi_manager_get_status(wifi_mgr_status_t *out);

/**
 * @brief 状态枚举的可读名称，用于界面显示
 */
const char *wifi_manager_state_name(wifi_mgr_state_t state);

/**
 * @brief 发起异步扫描；完成后结果可通过 wifi_manager_scan_results 读取
 */
esp_err_t wifi_manager_scan_start(void);

/**
 * @brief 读取最近一次扫描结果（按信号强度降序）
 *
 * @return 实际写入的条目数
 */
int wifi_manager_scan_results(wifi_mgr_ap_t *out, int max_count);

/**
 * @brief 连接指定网络；凭据由 ESP-IDF 写入 NVS，不会打印到日志
 */
esp_err_t wifi_manager_connect(const char *ssid, const char *password);

/**
 * @brief 主动断开，且不再自动重连
 */
esp_err_t wifi_manager_disconnect(void);

/**
 * @brief 断开并清除 NVS 中保存的全部 Wi-Fi 凭据
 */
esp_err_t wifi_manager_forget(void);

/**
 * @brief 开启或关闭 Wi-Fi（后台异步执行 esp_wifi_start / esp_wifi_stop）
 */
esp_err_t wifi_manager_set_enabled(bool enabled);

#ifdef __cplusplus
}
#endif
