// All talk with the API server, from one task: sends queued checkbox changes
// (PUT /intake, see intake.h), then fetches GET /dashboard for the day on screen. Runs as
// soon as Wi-Fi (re)connects, every api.refresh_minutes, and when woken by the UI.
// Today's last good response is saved on the microSD card (cache/dashboard.json) and
// shown, marked offline, when the server can't be reached.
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

// Loads the cached response from the card (if card_mounted) and starts the API task.
// base_url: api.url from settings.json, no trailing slash ("" = never fetch).
// Call intake_init() first.
void api_start(const char *base_url, int refresh_minutes, bool card_mounted, api_update_cb_t cb);

// Wakes the API task now: send pending changes, then fetch.
void api_refresh_now(void);

// Shows another day: date is YYYY-MM-DD, or NULL for today (the server's today).
void api_show_date(const char *date);

typedef struct {
    api_status_t status;
    time_t fetched_at; // last successful fetch since boot; 0 if none (data from the card)
    bool is_today;     // the data is for today: no "next day"
} api_info_t;

// Copies the data on screen, with pending checkbox changes applied.
void api_get_dashboard(dashboard_t *out, api_info_t *info);
