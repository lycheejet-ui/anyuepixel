#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/time.h>
#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"

#ifndef CONFIG_LWIP_SNTP_MAX_SERVERS
#define CONFIG_LWIP_SNTP_MAX_SERVERS 4
#endif

static const char *const NETIF_SNTP_EVENT = "NETIF_SNTP";

typedef enum {
    NETIF_SNTP_TIME_SYNC = 0,
} esp_netif_sntp_event_t;

typedef struct esp_netif_sntp_time_sync {
    struct timeval tv;
} esp_netif_sntp_time_sync_t;

typedef void (*esp_sntp_time_cb_t)(struct timeval *tv);

typedef struct esp_sntp_config {
    bool smooth_sync;
    bool server_from_dhcp;
    bool wait_for_sync;
    bool start;
    esp_sntp_time_cb_t sync_cb;
    bool renew_servers_after_new_IP;
    int ip_event_to_renew;
    size_t index_of_first_server;
    size_t num_of_servers;
    const char *servers[CONFIG_LWIP_SNTP_MAX_SERVERS];
} esp_sntp_config_t;

#define ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(servers_in_list, list_of_servers) { \
    .smooth_sync = false, \
    .server_from_dhcp = false, \
    .wait_for_sync = true, \
    .start = true, \
    .sync_cb = NULL, \
    .renew_servers_after_new_IP = false, \
    .ip_event_to_renew = 0, \
    .index_of_first_server = 0, \
    .num_of_servers = (servers_in_list), \
    .servers = list_of_servers, \
}

static inline esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *cfg)
{
    (void)cfg;
    return ESP_OK;
}
static inline esp_err_t esp_netif_sntp_start(void) { return ESP_OK; }
static inline esp_err_t esp_netif_sntp_sync_wait(TickType_t tout)
{
    (void)tout;
    return ESP_OK;
}
