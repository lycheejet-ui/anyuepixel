#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t api_portal_start(void);
void api_portal_stop(void);
bool api_portal_is_active(void);
const char *api_portal_ssid(void);
const char *api_portal_password(void);
const char *api_portal_url(void);

#ifdef __cplusplus
}
#endif
