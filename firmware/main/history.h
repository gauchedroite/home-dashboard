// GET /history?to=&days=7 (api/README.md): for each meal, which categories were logged on
// each of 7 days. For Historique.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "dashboard.h"

#define HIST_DAYS 7
#define HIST_MAX_ROWS 20 // offered categories (up to 14) plus removed ones logged that week

typedef struct {
    char name[DASH_NAME_SIZE];
    bool checked[HIST_DAYS];
} hist_row_t;

typedef struct {
    char name[DASH_NAME_SIZE];
    uint32_t color;
    int n_rows;
    hist_row_t rows[HIST_MAX_ROWS];
} hist_meal_t;

typedef struct {
    int n_dates;
    char dates[HIST_DAYS][11]; // oldest first
    int n_meals;
    hist_meal_t meals[DASH_MAX_MEALS];
} history_t;

// Parses a /history response into *out (zeroed first). Rows past HIST_MAX_ROWS are
// dropped. False when json is not a /history response of 7 days.
bool history_parse(const char *json, size_t len, history_t *out);
