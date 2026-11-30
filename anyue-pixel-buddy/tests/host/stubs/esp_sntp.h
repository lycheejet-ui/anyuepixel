#pragma once

#include <sys/time.h>

typedef void (*sntp_sync_time_cb_t)(struct timeval *tv);

#define ESP_SNTP_OPMODE_POLL 0

static inline void esp_sntp_setoperatingmode(int mode) { (void)mode; }
static inline void esp_sntp_setservername(int idx, const char *srv) { (void)idx; (void)srv; }
static inline void esp_sntp_set_time_sync_notification_cb(sntp_sync_time_cb_t cb) { (void)cb; }
static inline void esp_sntp_init(void) {}
static inline void esp_sntp_restart(void) {}
