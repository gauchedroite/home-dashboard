// GET /dashboard response (see api/README.md), parsed into fixed-size C structs so the
// screens never touch JSON. Text is UTF-8, cut on a character boundary if too long.
#pragma once

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DASH_MAX_FORECAST 5
#define DASH_MAX_MEALS 3      // the API sends 3; Accueil has 3 columns
#define DASH_MAX_CATEGORIES 6 // "the firmware shows the first 6"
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
