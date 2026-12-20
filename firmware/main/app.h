// Glue between Paramètres and the rest of the firmware (main.c).
#pragma once

#include <stdbool.h>

typedef enum {
    CHANGED_WIFI = 1 << 0,    // wifi.ssid or wifi.password: join the new network
    CHANGED_SERVER = 1 << 1,  // api.url: fetch from it
    CHANGED_REFRESH = 1 << 2, // api.refresh_minutes
    CHANGED_DISPLAY = 1 << 3, // brightness, dim and sleep times
    CHANGED_TIME = 1 << 4,    // time zone or 24 h clock: redraw the times
    CHANGED_OTHER = 1 << 5,   // stored only (theme, audio, button bar)
} app_change_t;

// Paramètres calls this after changing g_settings (LVGL task, display lock held): saves
// settings.json and applies what changed at once. Returns false when settings.json could
// not be written; the change still applies until the next restart.
bool app_settings_changed(unsigned changes);
