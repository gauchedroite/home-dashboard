// All talk with the API server, from one task: sends queued checkbox changes
// (PUT /intake, see intake.h), then fetches GET /dashboard for the day on screen, then
// GET /schedule for Horaire. Runs as
// soon as Wi-Fi (re)connects, every api.refresh_minutes, and when woken by the UI.
// Today's last good response is saved on the microSD card (cache/dashboard.json) and
// shown, marked offline, when the server can't be reached.
#pragma once

#include <stdbool.h>
#include <time.h>
#include "dashboard.h"
#include "category.h"
#include "history.h"
#include "schedule.h"

typedef enum {
    API_NO_DATA, // nothing fetched and no cache
    API_ONLINE,  // the data comes from the last fetch, which succeeded
    API_OFFLINE, // the last fetch failed: the data is older (or from the card)
} api_status_t;

// Called after every fetch attempt, from the API task (not the LVGL task).
typedef void (*api_update_cb_t)(void);

// Loads the cached response from the card (if card_mounted) and starts the API task.
// base_url: api.url from settings.json, no trailing slash ("" = none until api_set_server).
// Call intake_init() first.
void api_start(const char *base_url, int refresh_minutes, bool card_mounted, api_update_cb_t cb);

// Wakes the API task now: send pending changes, then fetch.
void api_refresh_now(void);

// Another server ("" = none: stop fetching), or another refresh rate. Fetch at once.
// Any task.
void api_set_server(const char *base_url);
void api_set_refresh(int minutes);

// Détails: GET /categories/{id}?date=, outside the API task. Blocks up to 10 s. False
// when there is no server, no answer, or not a valid response.
bool api_fetch_category(const char *category_id, const char *date, category_t *out);

// The server's today (YYYY-MM-DD), learned from /dashboard; "" until a fetch succeeds.
void api_today(char out[11]);

// Historique: GET /history for the 7 days ending on `to`, outside the API task. Blocks
// up to 10 s. The current week is saved to cache/history.json and read back from there
// when the server can't be reached: API_ONLINE (fetched), API_OFFLINE (from the card),
// API_NO_DATA (neither).
api_status_t api_fetch_history(const char *to, history_t *out);

// "Tester la connexion": GET <base_url>/dashboard once, outside the API task. Blocks up
// to 10 s. Returns the HTTP status (-1: no answer) and sets *ms to the time taken.
int api_test(const char *base_url, int *ms);

// Shows another day: date is YYYY-MM-DD, or NULL for today (the server's today).
void api_show_date(const char *date);

typedef struct {
    api_status_t status;
    time_t fetched_at; // last successful fetch since boot; 0 if none (data from the card)
    bool is_today;     // the data is for today: no "next day"
} api_info_t;

// Copies the data on screen, with pending checkbox changes applied.
void api_get_dashboard(dashboard_t *out, api_info_t *info);

// Copies the last /schedule (this week and next; fetched after each good /dashboard,
// cached in cache/schedule.json). today: the server's today, "" until a fetch succeeds.
void api_get_schedule(schedule_t *out, api_status_t *status, char today[11]);
