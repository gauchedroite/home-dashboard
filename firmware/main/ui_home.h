// Accueil: header (date, shift, weather, day and screen buttons), offline banner, and the
// 3 meal cards with their checkboxes. Layout and colours: firmware/DESIGN.md.
#pragma once

#include "lvgl.h"

// Builds the screen on scr. Call with the display lock held.
void ui_home_create(lv_obj_t *scr);

// Redraws from the API's current data. Any task; takes the display lock.
void ui_home_refresh(void);

// Why the device is offline, shown in the banner ahead of "server unreachable": a
// settings or Wi-Fi problem in French, or NULL when there is none. Any task.
void ui_home_set_problem(const char *text);
