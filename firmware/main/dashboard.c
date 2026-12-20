#include "dashboard.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "dashboard";

bool dash_copy_string(const cJSON *item, char *out, size_t size)
{
    out[0] = '\0';
    if (!cJSON_IsString(item)) return false;
    size_t n = strlen(item->valuestring);
    if (n >= size) {
        n = size - 1;
        while (n > 0 && ((unsigned char)item->valuestring[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, item->valuestring, n);
    out[n] = '\0';
    return true;
}

static bool copy_text(const cJSON *obj, const char *key, char *out, size_t size)
{
    return dash_copy_string(cJSON_GetObjectItemCaseSensitive(obj, key), out, size);
}

// An id must arrive whole: it is sent back in PUT /intake.
static bool copy_id(const cJSON *obj, char *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, "id");
    if (!cJSON_IsString(item) || !item->valuestring[0] || strlen(item->valuestring) >= DASH_ID_SIZE) {
        return false;
    }
    strcpy(out, item->valuestring);
    return true;
}

static int read_temp(const cJSON *obj, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(item) ? (int)lround(item->valuedouble) : DASH_NONE;
}

static dash_icon_t read_icon(const cJSON *obj)
{
    static const char *const NAMES[] = {
        [DASH_ICON_CLEAR] = "clear", [DASH_ICON_PARTLY_CLOUDY] = "partly-cloudy",
        [DASH_ICON_CLOUDY] = "cloudy", [DASH_ICON_RAIN] = "rain", [DASH_ICON_SNOW] = "snow",
        [DASH_ICON_SLEET] = "sleet", [DASH_ICON_STORM] = "storm", [DASH_ICON_FOG] = "fog",
    };
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, "icon");
    if (!cJSON_IsString(item)) return DASH_ICON_UNKNOWN;
    for (int i = 1; i < (int)(sizeof(NAMES) / sizeof(NAMES[0])); i++) {
        if (strcmp(item->valuestring, NAMES[i]) == 0) return i;
    }
    return DASH_ICON_UNKNOWN;
}

uint32_t dash_read_color(const cJSON *obj)
{
    char text[8];
    if (copy_text(obj, "color", text, sizeof(text)) && text[0] == '#' && strlen(text) == 7) {
        char *end;
        unsigned long v = strtoul(text + 1, &end, 16);
        if (*end == '\0') return (uint32_t)v;
    }
    return 0x5B6168; // neutral grey
}

static void read_weather(const cJSON *w, dashboard_t *d)
{
    d->has_weather = cJSON_IsObject(w);
    if (!d->has_weather) return;

    const cJSON *now = cJSON_GetObjectItemCaseSensitive(w, "now");
    d->now.has_now = cJSON_IsObject(now);
    if (d->now.has_now) {
        d->now.icon = read_icon(now);
        d->now.temp = read_temp(now, "temp");
        copy_text(now, "text", d->now.text, sizeof(d->now.text));
    }

    const cJSON *today = cJSON_GetObjectItemCaseSensitive(w, "today");
    d->today_min = read_temp(today, "min");
    d->today_max = read_temp(today, "max");

    const cJSON *f;
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(w, "forecast")) {
        if (d->n_forecast == DASH_MAX_FORECAST) break;
        dash_forecast_t *out = &d->forecast[d->n_forecast];
        if (!copy_text(f, "date", out->date, sizeof(out->date))) continue;
        out->icon = read_icon(f);
        out->min = read_temp(f, "min");
        out->max = read_temp(f, "max");
        d->n_forecast++;
    }
}

dash_shift_t dash_read_shift(const cJSON *s, char start[6], char end[6])
{
    char type[16];
    copy_text(s, "type", type, sizeof(type));
    copy_text(s, "start", start, 6);
    copy_text(s, "end", end, 6);
    return strcmp(type, "day") == 0        ? DASH_SHIFT_DAY
           : strcmp(type, "night") == 0    ? DASH_SHIFT_NIGHT
           : strcmp(type, "vacation") == 0 ? DASH_SHIFT_VACATION
           : strcmp(type, "off") == 0      ? DASH_SHIFT_OFF
                                           : DASH_SHIFT_UNKNOWN;
}

static void read_shift(const cJSON *s, dashboard_t *d)
{
    d->shift.type = dash_read_shift(s, d->shift.start, d->shift.end);
}

int dash_card_columns(int meal_index, int n_meals)
{
    return n_meals == 2 && meal_index == 1 ? 2 : 1;
}

static void read_meals(const cJSON *meals, dashboard_t *d)
{
    const cJSON *m;
    cJSON_ArrayForEach(m, meals) {
        if (d->n_meals == DASH_MAX_MEALS) {
            ESP_LOGW(TAG, "more than %d meals: the rest are ignored", DASH_MAX_MEALS);
            break;
        }
        dash_meal_t *meal = &d->meals[d->n_meals];
        memset(meal, 0, sizeof(*meal));
        if (!copy_id(m, meal->id)) {
            ESP_LOGW(TAG, "meal without a usable id skipped");
            continue;
        }
        copy_text(m, "name", meal->name, sizeof(meal->name));
        meal->color = dash_read_color(m);

        const cJSON *c;
        cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(m, "categories")) {
            if (meal->n_categories == DASH_MAX_CATEGORIES) break; // cut again below
            dash_category_t *cat = &meal->categories[meal->n_categories];
            if (!copy_id(c, cat->id)) {
                ESP_LOGW(TAG, "%s: category without a usable id skipped", meal->id);
                continue;
            }
            copy_text(c, "name", cat->name, sizeof(cat->name));
            cat->checked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(c, "checked"));
            meal->n_categories++;
        }
        d->n_meals++;
    }
    // Only what each card shows, so the count « 3 / 5 » and the boxes agree.
    for (int k = 0; k < d->n_meals; k++) {
        int max = dash_card_columns(k, d->n_meals) * DASH_ROWS_PER_COLUMN;
        if (d->meals[k].n_categories > max) d->meals[k].n_categories = max;
    }
}

bool dashboard_parse(const char *json, size_t len, dashboard_t *out)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    bool ok = false;
    memset(out, 0, sizeof(*out));

    const cJSON *meals = cJSON_GetObjectItemCaseSensitive(root, "meals");
    if (!cJSON_IsObject(root) || !cJSON_IsArray(meals) ||
        !copy_text(root, "date", out->date, sizeof(out->date)) || strlen(out->date) != 10) {
        ESP_LOGW(TAG, "not a /dashboard response");
        goto done;
    }
    read_weather(cJSON_GetObjectItemCaseSensitive(root, "weather"), out);
    read_shift(cJSON_GetObjectItemCaseSensitive(root, "shift"), out);
    read_meals(meals, out);
    ok = true;

done:
    cJSON_Delete(root);
    return ok;
}
