// Backlight: display.brightness from the settings, dimmed after display.dim_after_minutes
// without a touch and turned off after display.sleep_after_minutes (0 = never). A touch
// brings it back; the touch that wakes a dark screen does nothing else.
#pragma once

typedef enum { LEVEL_ON, LEVEL_DIM, LEVEL_OFF } power_level_t;

// Starts watching for idle time. Call once the display is up, with the display lock held.
void power_start(void);

// Applies g_settings.display at once (brightness, dim and sleep times). LVGL task only.
void power_apply(void);

// The screen's current level. Any task.
power_level_t power_level(void);
