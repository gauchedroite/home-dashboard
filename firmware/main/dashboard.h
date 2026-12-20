// GET /dashboard response (see api/README.md), parsed into fixed-size C structs so the
// screens never touch JSON. Text is UTF-8, cut on a character boundary if too long.
#pragma once

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DASH_MAX_FORECAST 5
#define DASH_MAX_MEALS 3      // the API sends 3; Accueil has 3 columns
// 7 rows of 64 px under a 64 px card header: 516 px with borders, in a body of 584 px
// (540 with the offline banner). An 8th row would not fit under the banner.
#define DASH_ROWS_PER_COLUMN 7
#define DASH_MAX_CATEGORIES 14 // a 2-column card; see dash_card_columns()
#define DASH_ID_SIZE 48
#define DASH_NAME_SIZE 64
#define DASH_TEXT_SIZE 96

#define DASH_NONE INT_MIN // a temperature the API sent as null

typedef enum {
    DASH_ICON_UNKNOWN, // a value this firmware doesn't know yet
    DASH_ICON_CLEAR,
    DASH_ICON_PARTLY_CLOUDY,
    DASH_ICON_CLOUDY,
    DASH_ICON_RAIN,
    DASH_ICON_SNOW,
    DASH_ICON_SLEET,
    DASH_ICON_STORM,
    DASH_ICON_FOG,
} dash_icon_t;

typedef enum {
    DASH_SHIFT_UNKNOWN,
    DASH_SHIFT_DAY,
    DASH_SHIFT_NIGHT,
    DASH_SHIFT_VACATION,
    DASH_SHIFT_OFF,
} dash_shift_t;

typedef struct {
    char date[11]; // YYYY-MM-DD
    dash_icon_t icon;
    int min, max; // DASH_NONE when null
} dash_forecast_t;

typedef struct {
    char id[DASH_ID_SIZE];
    char name[DASH_NAME_SIZE];
    bool checked;
} dash_category_t;

// Accueil's body has 3 columns: with 3 meals each gets one, with 2 meals the second
// spans 2 (Dîner/Souper: 14 rows, in 2 columns of 7). Each column shows 7 categories;
// the parser keeps only what the meal's card shows. Same rule as the admin's maxPerMeal().
int dash_card_columns(int meal_index, int n_meals);

typedef struct {
    char id[DASH_ID_SIZE];
    char name[DASH_NAME_SIZE];
    uint32_t color; // 0xRRGGBB
    int n_categories;
    dash_category_t categories[DASH_MAX_CATEGORIES];
} dash_meal_t;

typedef struct {
    char date[11];

    bool has_weather; // false for a past date or when the server has no forecast yet
    struct {
        bool has_now;
        dash_icon_t icon;
        int temp;
        char text[DASH_TEXT_SIZE];
    } now;
    int today_min, today_max; // DASH_NONE when null
    int n_forecast;
    dash_forecast_t forecast[DASH_MAX_FORECAST];

    struct {
        dash_shift_t type;
        char start[6], end[6]; // "23:00"; "" for vacation and off
    } shift;

    int n_meals;
    dash_meal_t meals[DASH_MAX_MEALS];
} dashboard_t;

// Parses a /dashboard body. Returns false (and leaves *out unspecified) when it is not
// JSON, or lacks "date" or "meals". Anything else missing or unknown is tolerated.
bool dashboard_parse(const char *json, size_t len, dashboard_t *out);

// A "shift" object ({type, start, end}), also used by /schedule. start and end are
// "HH:MM" or "". NULL or a wrong type gives DASH_SHIFT_UNKNOWN.
struct cJSON;
dash_shift_t dash_read_shift(const struct cJSON *shift, char start[6], char end[6]);

// Copies a JSON string, cut on a UTF-8 character boundary if it does not fit. False when
// item is not a string (out is then "").
bool dash_copy_string(const struct cJSON *item, char *out, size_t size);

// obj's "color" ("#RRGGBB") as 0xRRGGBB; a neutral grey when missing or malformed.
uint32_t dash_read_color(const struct cJSON *obj);
