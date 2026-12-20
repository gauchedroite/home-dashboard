// Paramètres: Wi-Fi, API server, display, audio, inputs, date and time, firmware and
// restart, from the mockup (firmware/DESIGN.md). Every change is saved to settings.json
// at once and applied without a restart (app.h).
#pragma once

#include "wifi.h"

// Shows Paramètres; Retour comes back to the screen that was active. LVGL task.
void ui_settings_open(void);

// The Wi-Fi state for the status line. Any task; takes the display lock.
void ui_settings_set_wifi(wifi_state_t state, const char *ip);
