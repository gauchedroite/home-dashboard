#include "intake.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "bsp/esp-bsp.h"
#include "cJSON.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "intake";

#define MAX_PENDING 64 // a few days of ticking offline; the oldest is dropped beyond
#define CACHE_DIR BSP_SD_MOUNT_POINT "/cache"
#define QUEUE_FILE CACHE_DIR "/queue.jsonl"
#define QUEUE_TMP CACHE_DIR "/queue.tmp"

static SemaphoreHandle_t s_lock;
EXT_RAM_BSS_ATTR static intake_change_t s_queue[MAX_PENDING]; // oldest first; PSRAM
static int s_count;
static bool s_card;

static bool same_box(const intake_change_t *a, const intake_change_t *b)
{
    return strcmp(a->date, b->date) == 0 && strcmp(a->meal, b->meal) == 0 &&
           strcmp(a->category, b->category) == 0;
}

static void remove_at(int i)
{
    memmove(&s_queue[i], &s_queue[i + 1], (s_count - i - 1) * sizeof(s_queue[0]));
    s_count--;
}

// Rewrites the whole file (it is small): new file, then swap, so a power cut never
// leaves half a queue. Called with s_lock held.
static void save(void)
{
    if (!s_card) return;
    if (s_count == 0) {
        remove(QUEUE_FILE);
        return;
    }
    if (mkdir(CACHE_DIR, 0775) != 0 && errno != EEXIST) return;
    FILE *f = fopen(QUEUE_TMP, "w");
    if (!f) {
        ESP_LOGW(TAG, "can't write %s", QUEUE_TMP);
        return;
    }
    bool ok = true;
    for (int i = 0; i < s_count && ok; i++) {
        const intake_change_t *c = &s_queue[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "date", c->date);
        cJSON_AddStringToObject(o, "meal", c->meal);
        cJSON_AddStringToObject(o, "category", c->category);
        cJSON_AddBoolToObject(o, "checked", c->checked);
        char *line = cJSON_PrintUnformatted(o);
        ok = line && fprintf(f, "%s\n", line) > 0;
        cJSON_free(line);
        cJSON_Delete(o);
    }
    ok = (fclose(f) == 0) && ok;
    if (ok) {
        remove(QUEUE_FILE); // FAT can't rename over an existing file
        ok = rename(QUEUE_TMP, QUEUE_FILE) == 0;
    }
    if (!ok) ESP_LOGW(TAG, "can't save %s", QUEUE_FILE);
}

static bool copy_field(const cJSON *o, const char *key, char *out, size_t size)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsString(v) || !v->valuestring[0] || strlen(v->valuestring) >= size) return false;
    strcpy(out, v->valuestring);
    return true;
}

void intake_init(bool card_mounted)
{
    s_lock = xSemaphoreCreateMutex();
    s_card = card_mounted;
    if (!s_card) return;

    FILE *f = fopen(QUEUE_FILE, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f) && s_count < MAX_PENDING) {
        cJSON *o = cJSON_Parse(line);
        intake_change_t c = {0};
        const cJSON *checked = cJSON_GetObjectItemCaseSensitive(o, "checked");
        if (copy_field(o, "date", c.date, sizeof(c.date)) &&
            copy_field(o, "meal", c.meal, sizeof(c.meal)) &&
            copy_field(o, "category", c.category, sizeof(c.category)) && cJSON_IsBool(checked)) {
            c.checked = cJSON_IsTrue(checked);
            s_queue[s_count++] = c;
        } else {
            ESP_LOGW(TAG, "bad line in %s skipped", QUEUE_FILE);
        }
        cJSON_Delete(o);
    }
    fclose(f);
    if (s_count) ESP_LOGI(TAG, "%d unsent change(s) from the last run", s_count);
}

void intake_set(const char *date, const char *meal, const char *category, bool checked)
{
    intake_change_t c = {.checked = checked};
    snprintf(c.date, sizeof(c.date), "%s", date);
    snprintf(c.meal, sizeof(c.meal), "%s", meal);
    snprintf(c.category, sizeof(c.category), "%s", category);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (same_box(&s_queue[i], &c)) {
            remove_at(i);
            break;
        }
    }
    if (s_count == MAX_PENDING) {
        ESP_LOGW(TAG, "queue full: oldest change dropped");
        remove_at(0);
    }
    s_queue[s_count++] = c;
    save();
    xSemaphoreGive(s_lock);
}

bool intake_peek(intake_change_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool any = s_count > 0;
    if (any) *out = s_queue[0];
    xSemaphoreGive(s_lock);
    return any;
}

void intake_done(const intake_change_t *sent)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (same_box(&s_queue[i], sent)) {
            // Ticked again while the request was in flight: keep the newer value.
            if (s_queue[i].checked == sent->checked) {
                remove_at(i);
                save();
            }
            break;
        }
    }
    xSemaphoreGive(s_lock);
}

int intake_pending(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_count;
    xSemaphoreGive(s_lock);
    return n;
}

void intake_overlay(dashboard_t *d)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        const intake_change_t *c = &s_queue[i];
        if (strcmp(c->date, d->date) != 0) continue;
        for (int m = 0; m < d->n_meals; m++) {
            if (strcmp(d->meals[m].id, c->meal) != 0) continue;
            for (int k = 0; k < d->meals[m].n_categories; k++) {
                if (strcmp(d->meals[m].categories[k].id, c->category) == 0) {
                    d->meals[m].categories[k].checked = c->checked;
                }
            }
        }
    }
    xSemaphoreGive(s_lock);
}
