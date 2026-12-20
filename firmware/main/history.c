#include "history.h"

#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "history";

bool history_parse(const char *json, size_t len, history_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    const cJSON *dates = cJSON_GetObjectItemCaseSensitive(root, "dates");
    const cJSON *meals = cJSON_GetObjectItemCaseSensitive(root, "meals");
    bool ok = cJSON_IsObject(root) && cJSON_IsArray(dates) && cJSON_IsArray(meals) &&
              cJSON_GetArraySize(dates) == HIST_DAYS;
    if (ok) {
        const cJSON *d;
        cJSON_ArrayForEach(d, dates) {
            if (!dash_copy_string(d, out->dates[out->n_dates], 11) || strlen(out->dates[out->n_dates]) != 10) {
                ok = false;
                break;
            }
            out->n_dates++;
        }
    }
    if (!ok) {
        ESP_LOGW(TAG, "not a 7-day /history response");
        cJSON_Delete(root);
        memset(out, 0, sizeof(*out));
        return false;
    }
    const cJSON *m;
    cJSON_ArrayForEach(m, meals) {
        if (out->n_meals == DASH_MAX_MEALS) break;
        hist_meal_t *meal = &out->meals[out->n_meals++];
        dash_copy_string(cJSON_GetObjectItemCaseSensitive(m, "name"), meal->name, sizeof(meal->name));
        meal->color = dash_read_color(m);
        const cJSON *r;
        cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(m, "rows")) {
            if (meal->n_rows == HIST_MAX_ROWS) break;
            hist_row_t *row = &meal->rows[meal->n_rows++];
            dash_copy_string(cJSON_GetObjectItemCaseSensitive(r, "name"), row->name, sizeof(row->name));
            int i = 0;
            const cJSON *c;
            cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(r, "checked")) {
                if (i == HIST_DAYS) break;
                row->checked[i++] = cJSON_IsTrue(c);
            }
        }
    }
    cJSON_Delete(root);
    return true;
}
