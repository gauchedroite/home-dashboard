// Wall clock set over the network (SNTP). The time zone comes from settings.json and
// must be set (setenv("TZ") + tzset()) before localtime_r() is used.
#pragma once

#include <stdbool.h>

// Starts SNTP (pool.ntp.org, re-synced every hour). Call after wifi_start(): it needs
// esp_netif. Returns at once; the first sync happens once Wi-Fi is up.
void clock_start(void);

// True once the time has been set at least once since boot.
bool clock_is_set(void);
