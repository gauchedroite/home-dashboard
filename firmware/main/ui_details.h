// Détails de l'aliment: one category's sections from the API (chips, list or paragraph),
// its checkbox for the day, and the last 7 days. Layout: firmware/DESIGN.md.
#pragma once

#include <stdbool.h>
#include "dashboard.h"

// Shows Détails for a category of a meal on date (YYYY-MM-DD, the day Accueil shows),
// fetching its details. Retour comes back to the screen that was active. LVGL task.
void ui_details_open(const char *date, bool is_today, const dash_meal_t *meal,
                     const dash_category_t *category);
