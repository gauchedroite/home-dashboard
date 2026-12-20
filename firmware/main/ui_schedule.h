// Horaire: this week and next (Sunday to Saturday) as a 7×2 grid, each day with the
// daughter's shift and the grand-daughter's school day. Layout: firmware/DESIGN.md.
#pragma once

// Shows Horaire; Retour comes back to the screen that was active. LVGL task.
void ui_schedule_open(void);

// Redraws from the API's current data, if the screen exists. Any task; takes the
// display lock.
void ui_schedule_refresh(void);
