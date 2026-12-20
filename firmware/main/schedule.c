#include "schedule.h"

#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "schedule";

static school_t read_school(const cJSON *item)
{
    const char *s = cJSON_IsString(item) ? item->valuestring : "";
    return strcmp(s, "school") == 0        ? SCHOOL_DAY
           : strcmp(s, "pedagogical") == 0 ? SCHOOL_PEDAGOGICAL
           : strcmp(s, "holiday") == 0     ? SCHOOL_HOLIDAY
           : strcmp(s, "weekend") == 0     ? SCHOOL_WEEKEND
                                           : SCHOOL_UNKNOWN;
}

bool schedule_parse(const char *json, size_t len, schedule_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(root, "days");
    if (!cJSON_IsObject(root) || !cJSON_IsArray(days)) {
        ESP_LOGW(TAG, "not a /schedule response");
        cJSON_Delete(root);
        return false;
    }
    const cJSON *d;
    cJSON_ArrayForEach(d, days) {
        if (out->n_days == SCHED_DAYS) break;
        const cJSON *date = cJSON_GetObjectItemCaseSensitive(d, "date");
        if (!cJSON_IsString(date) || strlen(date->valuestring) != 10) continue;
        schedule_day_t *day = &out->days[out->n_days++];
        strcpy(day->date, date->valuestring);
        day->shift = dash_read_shift(cJSON_GetObjectItemCaseSensitive(d, "shift"), day->start, day->end);
        day->school = read_school(cJSON_GetObjectItemCaseSensitive(d, "school"));
    }
    cJSON_Delete(root);
    return true;
}
