/*
 * Wi-Fi 管理服务
 *
 * 设计要点：
 *  - 所有可能阻塞的操作（扫描、连接、断开、清除凭据）都在独立 worker 任务中执行，
 *    界面任务只投递命令并读取快照，绝不阻塞 UI。
 *  - 状态与扫描结果由互斥锁保护，供界面线程安全读取。
 *  - 凭据交由 ESP-IDF 写入 NVS（WIFI_STORAGE_FLASH），日志只输出 SSID，绝不输出密码。
 */

#include "wifi_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "calendar_service.h"
#include "market_service.h"
#include "time_sync.h"
#include "weather_service.h"

static const char *TAG = "wifi_mgr";

#define WIFI_TASK_STACK         4096
#define WIFI_TASK_PRIO          5
#define WIFI_QUEUE_LEN          4

#define RECONNECT_MAX_ATTEMPTS  6
#define RECONNECT_BASE_MS       1000U
#define RECONNECT_MAX_MS        30000U

typedef enum {
    CMD_SCAN = 0,
    CMD_CONNECT,
    CMD_DISCONNECT,
    CMD_FORGET,
    CMD_RECONNECT,
    CMD_ENABLE,
    CMD_DISABLE,
} wifi_cmd_t;

typedef struct {
    wifi_cmd_t cmd;
    char ssid[WIFI_MGR_SSID_MAX];
    char pass[WIFI_MGR_PASS_MAX];
} wifi_msg_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_queue;
static esp_timer_handle_t s_retry_timer;
static esp_event_handler_instance_t s_wifi_inst;
static esp_event_handler_instance_t s_ip_inst;

static bool s_ready;
static bool s_enabled;
static bool s_user_disconnect;
static bool s_has_saved;
static bool s_is_connected;
static bool s_scanning;
static bool s_suppress_disc;
static wifi_mgr_state_t s_state = WIFI_MGR_STATE_UNINIT;
static char s_ssid[WIFI_MGR_SSID_MAX];
static char s_ip[WIFI_MGR_IP_MAX];
static int8_t s_rssi;
static uint8_t s_retry;
static char s_last_error[WIFI_MGR_ERR_MAX];

static wifi_mgr_ap_t s_aps[WIFI_MGR_AP_MAX];
static int s_ap_count;

/* ------------------------------------------------------------------ */
/* 内部工具                                                            */
/* ------------------------------------------------------------------ */

static void lock(void)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

/* ssid 字段不保证以 NUL 结尾，按 32 字节上限安全拷贝 */
static void copy_ssid(char *dst, const uint8_t *src)
{
    size_t n = 0;
    while (n < (WIFI_MGR_SSID_MAX - 1U) && src[n] != 0U) {
        dst[n] = (char)src[n];
        n++;
    }
    dst[n] = '\0';
}

static void set_state(wifi_mgr_state_t state)
{
    lock();
    s_state = state;
    unlock();
}

static void set_error(const char *msg)
{
    lock();
    snprintf(s_last_error, sizeof(s_last_error), "%s", msg);
    unlock();
}

static void finish_scan_state(void)
{
    lock();
    s_scanning = false;
    if (!s_enabled) {
        s_state = WIFI_MGR_STATE_DISABLED;
    } else if (s_is_connected) {
        s_state = WIFI_MGR_STATE_CONNECTED;
    } else if (!s_user_disconnect && s_has_saved &&
               s_retry > 0U && s_retry <= RECONNECT_MAX_ATTEMPTS) {
        s_state = WIFI_MGR_STATE_RECONNECTING;
    } else {
        s_state = WIFI_MGR_STATE_IDLE;
    }
    unlock();
}

static void post_cmd(wifi_cmd_t cmd)
{
    if (s_queue == NULL) {
        return;
    }
    wifi_msg_t msg = {0};
    msg.cmd = cmd;
    (void)xQueueSend(s_queue, &msg, 0);
}

/* ------------------------------------------------------------------ */
/* 自动重连                                                            */
/* ------------------------------------------------------------------ */

static void retry_timer_cb(void *arg)
{
    (void)arg;
    post_cmd(CMD_RECONNECT);
}

static void schedule_reconnect(void)
{
    uint8_t attempt;
    lock();
    attempt = s_retry;
    if (s_retry < UINT8_MAX) {
        s_retry++;
    }
    unlock();

    if (attempt >= RECONNECT_MAX_ATTEMPTS) {
        lock();
        s_state = WIFI_MGR_STATE_IDLE;
        snprintf(s_last_error, sizeof(s_last_error), "重连失败已达上限");
        unlock();
        ESP_LOGW(TAG, "自动重连达到上限（%d 次），停止重试", RECONNECT_MAX_ATTEMPTS);
        return;
    }

    uint32_t delay_ms = RECONNECT_BASE_MS << attempt;
    if (delay_ms > RECONNECT_MAX_MS) {
        delay_ms = RECONNECT_MAX_MS;
    }
    ESP_LOGI(TAG, "%u ms 后进行第 %u 次重连", (unsigned)delay_ms, (unsigned)(attempt + 1U));

    if (s_retry_timer != NULL) {
        (void)esp_timer_stop(s_retry_timer);
        (void)esp_timer_start_once(s_retry_timer, (uint64_t)delay_ms * 1000ULL);
    }
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        wifi_config_t conf = {0};
        if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != 0U) {
            lock();
            copy_ssid(s_ssid, conf.sta.ssid);
            s_has_saved = true;
            s_state = WIFI_MGR_STATE_CONNECTING;
            s_retry = 0;
            unlock();
            ESP_LOGI(TAG, "发现已保存网络，尝试自动连接：%s", s_ssid);
            (void)esp_wifi_connect();
        } else {
            set_state(WIFI_MGR_STATE_IDLE);
        }
        return;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        lock();
        if (!s_scanning) {
            s_state = WIFI_MGR_STATE_CONNECTING;
        }
        unlock();
        return;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        bool user_initiated;
        bool should_retry;

        lock();
        if (!s_enabled) {
            s_is_connected = false;
            s_suppress_disc = false;
            s_state = WIFI_MGR_STATE_DISABLED;
            s_ip[0] = '\0';
            s_rssi = 0;
            unlock();
            return;
        }
        if (s_suppress_disc) {
            s_suppress_disc = false;
            s_is_connected = false;
            s_ip[0] = '\0';
            s_rssi = 0;
            unlock();
            return;
        }
        user_initiated = s_user_disconnect;
        should_retry = !user_initiated && s_has_saved;
        s_is_connected = false;
        s_ip[0] = '\0';
        s_rssi = 0;
        if (!s_scanning) {
            if (user_initiated) {
                s_state = WIFI_MGR_STATE_IDLE;
                s_retry = 0;
            } else if (should_retry) {
                s_state = WIFI_MGR_STATE_RECONNECTING;
            } else {
                s_state = WIFI_MGR_STATE_IDLE;
            }
        } else if (user_initiated) {
            s_retry = 0;
        }
        snprintf(s_last_error, sizeof(s_last_error), "连接断开 (reason=%d)", ev->reason);
        unlock();

        ESP_LOGW(TAG, "STA 断开，reason=%d，%s", ev->reason,
                 should_retry ? "准备自动重连" : "不再重连");

        if (should_retry) {
            schedule_reconnect();
        }
        return;
    }
}

static void ip_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base != IP_EVENT || id != IP_EVENT_STA_GOT_IP) {
        return;
    }

    ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
    char ssid_copy[WIFI_MGR_SSID_MAX];
    char ip_copy[WIFI_MGR_IP_MAX];

    lock();
    snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
    snprintf(ip_copy, sizeof(ip_copy), "%s", s_ip);
    snprintf(ssid_copy, sizeof(ssid_copy), "%s", s_ssid);
    s_is_connected = true;
    s_suppress_disc = false;
    if (!s_scanning) {
        s_state = WIFI_MGR_STATE_CONNECTED;
    }
    s_retry = 0;
    s_last_error[0] = '\0';
    unlock();

    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        lock();
        s_rssi = ap.rssi;
        unlock();
    }

    ESP_LOGI(TAG, "Wi-Fi GOT_IP：ssid=%s  IP=%s", ssid_copy, ip_copy);
    time_sync_request();
    weather_service_on_wifi_connected();
    market_service_on_wifi_connected();
    (void)calendar_service_request_refresh();
}

/* ------------------------------------------------------------------ */
/* worker 任务                                                         */
/* ------------------------------------------------------------------ */

static void do_scan(void)
{
    lock();
    if (!s_enabled) {
        s_state = WIFI_MGR_STATE_DISABLED;
        unlock();
        return;
    }
    s_scanning = true;
    s_state = WIFI_MGR_STATE_SCANNING;
    unlock();

    wifi_scan_config_t cfg = {0};
    cfg.show_hidden = false;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;

    esp_err_t err = esp_wifi_scan_start(&cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "扫描失败: %s", esp_err_to_name(err));
        set_error("扫描失败");
        finish_scan_state();
        return;
    }

    uint16_t num = 0;
    if (esp_wifi_scan_get_ap_num(&num) != ESP_OK || num == 0) {
        lock();
        s_ap_count = 0;
        unlock();
        finish_scan_state();
        ESP_LOGI(TAG, "扫描完成，未发现接入点");
        return;
    }

    if (num > 32U) {
        num = 32U;
    }

    wifi_ap_record_t *recs = (wifi_ap_record_t *)calloc(num, sizeof(wifi_ap_record_t));
    if (recs == NULL) {
        set_error("内存不足");
        finish_scan_state();
        return;
    }

    if (esp_wifi_scan_get_ap_records(&num, recs) != ESP_OK) {
        free(recs);
        set_error("读取扫描结果失败");
        finish_scan_state();
        return;
    }

    wifi_mgr_ap_t found[WIFI_MGR_AP_MAX];
    int count = 0;

    for (uint16_t i = 0; i < num && count < WIFI_MGR_AP_MAX; i++) {
        if (recs[i].ssid[0] == 0U) {
            continue;   /* 隐藏网络不参与显示 */
        }

        char name[WIFI_MGR_SSID_MAX];
        copy_ssid(name, recs[i].ssid);

        bool dup = false;
        for (int k = 0; k < count; k++) {
            if (strcmp(found[k].ssid, name) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }

        snprintf(found[count].ssid, sizeof(found[count].ssid), "%s", name);
        found[count].rssi = recs[i].rssi;
        found[count].secure = (recs[i].authmode != WIFI_AUTH_OPEN);
        count++;
    }

    free(recs);

    /* 按信号强度降序插入排序，条目数上限很小，无需通用排序 */
    for (int i = 1; i < count; i++) {
        wifi_mgr_ap_t key = found[i];
        int j = i - 1;
        while (j >= 0 && found[j].rssi < key.rssi) {
            found[j + 1] = found[j];
            j--;
        }
        found[j + 1] = key;
    }

    lock();
    memcpy(s_aps, found, (size_t)count * sizeof(wifi_mgr_ap_t));
    s_ap_count = count;
    unlock();
    finish_scan_state();

    ESP_LOGI(TAG, "扫描完成，发现 %d 个接入点", count);
}

static void do_connect(const wifi_msg_t *msg)
{
    lock();
    bool en = s_enabled;
    unlock();
    if (!en) {
        set_error("Wi-Fi 已关闭");
        return;
    }
    wifi_config_t conf = {0};
    size_t ssid_len = strnlen(msg->ssid, WIFI_MGR_SSID_MAX - 1U);
    size_t pass_len = strnlen(msg->pass, WIFI_MGR_PASS_MAX - 1U);

    if (ssid_len == 0U) {
        set_error("SSID 为空");
        return;
    }

    memcpy(conf.sta.ssid, msg->ssid, ssid_len);
    memcpy(conf.sta.password, msg->pass, pass_len);
    conf.sta.threshold.authmode = WIFI_AUTH_OPEN;
    conf.sta.pmf_cfg.capable = true;
    conf.sta.pmf_cfg.required = false;

    lock();
    bool need_disc = s_is_connected ||
                     (s_state == WIFI_MGR_STATE_CONNECTING) ||
                     (s_state == WIFI_MGR_STATE_RECONNECTING);
    s_user_disconnect = false;
    s_is_connected = false;
    s_ip[0] = '\0';
    s_rssi = 0;
    s_retry = 0;
    s_has_saved = true;
    s_suppress_disc = need_disc;
    snprintf(s_ssid, sizeof(s_ssid), "%s", msg->ssid);
    s_state = WIFI_MGR_STATE_CONNECTING;
    s_last_error[0] = '\0';
    unlock();

    if (s_retry_timer != NULL) {
        (void)esp_timer_stop(s_retry_timer);
    }

    if (need_disc) {
        if (esp_wifi_disconnect() != ESP_OK) {
            lock();
            s_suppress_disc = false;
            unlock();
        }
    }

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "写入 Wi-Fi 配置失败: %s", esp_err_to_name(err));
        lock();
        s_suppress_disc = false;
        unlock();
        set_error("保存配置失败");
        set_state(WIFI_MGR_STATE_IDLE);
        return;
    }

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "发起连接失败: %s", esp_err_to_name(err));
        lock();
        s_suppress_disc = false;
        unlock();
        set_error("发起连接失败");
        set_state(WIFI_MGR_STATE_IDLE);
        return;
    }

    ESP_LOGI(TAG, "正在连接：%s", msg->ssid);
}

static void do_disconnect(void)
{
    lock();
    s_user_disconnect = true;
    s_is_connected = false;
    s_suppress_disc = false;
    s_state = WIFI_MGR_STATE_IDLE;
    s_retry = 0;
    s_ip[0] = '\0';
    s_rssi = 0;
    unlock();

    if (s_retry_timer != NULL) {
        (void)esp_timer_stop(s_retry_timer);
    }
    (void)esp_wifi_disconnect();
    ESP_LOGI(TAG, "已主动断开");
}

static void do_forget(void)
{
    lock();
    s_user_disconnect = true;
    s_is_connected = false;
    s_suppress_disc = false;
    unlock();

    if (s_retry_timer != NULL) {
        (void)esp_timer_stop(s_retry_timer);
    }
    (void)esp_wifi_disconnect();

    esp_err_t err = esp_wifi_restore();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "清除 Wi-Fi 凭据失败: %s", esp_err_to_name(err));
    }

    lock();
    s_has_saved = false;
    s_ssid[0] = '\0';
    s_ip[0] = '\0';
    s_rssi = 0;
    s_retry = 0;
    s_state = WIFI_MGR_STATE_IDLE;
    s_last_error[0] = '\0';
    unlock();

    ESP_LOGI(TAG, "已清除保存的 Wi-Fi 凭据");
}

static void do_enable(void)
{
    lock();
    if (s_enabled) {
        unlock();
        return;
    }
    s_enabled = true;
    s_user_disconnect = false;
    s_retry = 0;
    s_last_error[0] = '\0';
    s_state = WIFI_MGR_STATE_IDLE;
    unlock();

    esp_err_t err = esp_wifi_start();
    if (err != ESP_OK && err != ESP_ERR_WIFI_STATE) {
        ESP_LOGW(TAG, "esp_wifi_start 失败: %s", esp_err_to_name(err));
    } else {
        (void)esp_wifi_set_ps(WIFI_PS_NONE);
        ESP_LOGI(TAG, "Wi-Fi 已开启（省电已关闭）");
    }
}

static void do_disable(void)
{
    if (s_retry_timer != NULL) {
        (void)esp_timer_stop(s_retry_timer);
    }

    lock();
    s_enabled = false;
    s_user_disconnect = true;
    s_is_connected = false;
    s_scanning = false;
    s_suppress_disc = false;
    s_ap_count = 0;
    s_ip[0] = '\0';
    s_rssi = 0;
    s_retry = 0;
    s_last_error[0] = '\0';
    s_state = WIFI_MGR_STATE_DISABLED;
    unlock();

    (void)esp_wifi_disconnect();
    (void)esp_wifi_stop();
    ESP_LOGI(TAG, "Wi-Fi 已关闭");
}

static void wifi_worker(void *arg)
{
    (void)arg;
    wifi_msg_t msg;

    for (;;) {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        switch (msg.cmd) {
        case CMD_SCAN:
            do_scan();
            break;
        case CMD_CONNECT:
            do_connect(&msg);
            break;
        case CMD_DISCONNECT:
            do_disconnect();
            break;
        case CMD_FORGET:
            do_forget();
            break;
        case CMD_RECONNECT:
            lock();
            bool en = s_enabled;
            unlock();
            if (en && esp_wifi_connect() != ESP_OK) {
                schedule_reconnect();
            }
            break;
        case CMD_ENABLE:
            do_enable();
            break;
        case CMD_DISABLE:
            do_disable();
            break;
        default:
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 公共接口                                                            */
/* ------------------------------------------------------------------ */

esp_err_t wifi_manager_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(WIFI_QUEUE_LEN, sizeof(wifi_msg_t));
    if (s_lock == NULL || s_queue == NULL) {
        ESP_LOGE(TAG, "创建同步对象失败");
        return ESP_ERR_NO_MEM;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = retry_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "wifi_retry",
        .skip_unhandled_events = true,
    };
    esp_err_t err = esp_timer_create(&timer_args, &s_retry_timer);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init 失败: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "创建默认事件循环失败: %s", esp_err_to_name(err));
        return err;
    }

    if (esp_netif_create_default_wifi_sta() == NULL) {
        ESP_LOGE(TAG, "创建默认 STA netif 失败");
        return ESP_FAIL;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init 失败: %s", esp_err_to_name(err));
        return err;
    }

    (void)esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                              wifi_event_handler, NULL, &s_wifi_inst);
    (void)esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                              ip_event_handler, NULL, &s_ip_inst);

    /* 凭据写入 NVS，掉电后可自动重连 */
    (void)esp_wifi_set_storage(WIFI_STORAGE_FLASH);

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        return err;
    }

    if (xTaskCreate(wifi_worker, "wifi_mgr", WIFI_TASK_STACK, NULL, WIFI_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "创建 Wi-Fi worker 任务失败");
        return ESP_ERR_NO_MEM;
    }

    err = esp_wifi_start();
    if (err == ESP_OK) {
        (void)esp_wifi_set_ps(WIFI_PS_NONE);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start 失败: %s", esp_err_to_name(err));
        return err;
    }

    s_enabled = true;
    s_ready = true;
    ESP_LOGI(TAG, "Wi-Fi 服务已启动（STA 模式）");
    return ESP_OK;
}

bool wifi_manager_is_ready(void)
{
    return s_ready;
}

void wifi_manager_get_status(wifi_mgr_status_t *out)
{
    if (out == NULL) {
        return;
    }

    lock();
    out->state = s_state;
    out->enabled = s_enabled;
    out->connected = s_is_connected;
    out->has_saved_config = s_has_saved;
    snprintf(out->ssid, sizeof(out->ssid), "%s", s_ssid);
    snprintf(out->ip, sizeof(out->ip), "%s", s_ip);
    out->rssi = s_rssi;
    out->retry_count = s_retry;
    snprintf(out->last_error, sizeof(out->last_error), "%s", s_last_error);
    unlock();
}

const char *wifi_manager_state_name(wifi_mgr_state_t state)
{
    switch (state) {
    case WIFI_MGR_STATE_UNINIT:       return "未就绪";
    case WIFI_MGR_STATE_IDLE:         return "未连接";
    case WIFI_MGR_STATE_SCANNING:     return "扫描中";
    case WIFI_MGR_STATE_CONNECTING:   return "连接中";
    case WIFI_MGR_STATE_CONNECTED:    return "已连接";
    case WIFI_MGR_STATE_RECONNECTING: return "重连中";
    case WIFI_MGR_STATE_DISABLED:     return "已关闭";
    default:                          return "未知";
    }
}

esp_err_t wifi_manager_scan_start(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    wifi_msg_t msg = {0};
    msg.cmd = CMD_SCAN;
    return (xQueueSend(s_queue, &msg, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

int wifi_manager_scan_results(wifi_mgr_ap_t *out, int max_count)
{
    if (out == NULL || max_count <= 0) {
        return 0;
    }

    lock();
    int count = (s_ap_count < max_count) ? s_ap_count : max_count;
    memcpy(out, s_aps, (size_t)count * sizeof(wifi_mgr_ap_t));
    unlock();
    return count;
}

esp_err_t wifi_manager_connect(const char *ssid, const char *password)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_msg_t msg = {0};
    msg.cmd = CMD_CONNECT;
    snprintf(msg.ssid, sizeof(msg.ssid), "%s", ssid);
    snprintf(msg.pass, sizeof(msg.pass), "%s", (password != NULL) ? password : "");
    return (xQueueSend(s_queue, &msg, 0) == pdTRUE) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t wifi_manager_disconnect(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    post_cmd(CMD_DISCONNECT);
    return ESP_OK;
}

esp_err_t wifi_manager_forget(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    post_cmd(CMD_FORGET);
    return ESP_OK;
}

esp_err_t wifi_manager_set_enabled(bool enabled)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    post_cmd(enabled ? CMD_ENABLE : CMD_DISABLE);
    return ESP_OK;
}
