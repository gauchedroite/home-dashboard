// Keeps the latest GET /dashboard in RAM: fetched at boot, every api.refresh_minutes,
// and as soon as Wi-Fi (re)connects. The last good response is saved on the microSD
// card (cache/dashboard.json) and shown, marked offline, when the server can't be reached.
#pragma once

#include <stdbool.h>
#include <time.h>
#include "dashboard.h"

typedef enum {
    API_NO_DATA, // nothing fetched and no cache
    API_ONLINE,  // the data comes from the last fetch, which succeeded
    API_OFFLINE, // the last fetch failed: the data is older (or from the card)
} api_status_t;

// Called after every fetch attempt, from the API task (not the LVGL task).
typedef void (*api_update_cb_t)(void);

// Loads the cached response from the card (if card_mounted) and starts the fetch task.
// base_url: api.url from settings.json, no trailing slash ("" = never fetch).
void api_start(const char *base_url, int refresh_minutes, bool card_mounted, api_update_cb_t cb);

// Wakes the fetch task now (call when Wi-Fi gets an address).
void api_refresh_now(void);

// Copies the current data. Returns the status; *fetched_at is the time of the last
// successful fetch since boot, 0 if the data comes from the card cache or there is none.
api_status_t api_get_dashboard(dashboard_t *out, time_t *fetched_at);
