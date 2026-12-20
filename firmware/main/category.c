#include "category.h"

#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "category";

static void read_section(const cJSON *s, cat_section_t *out)
{
    dash_copy_string(cJSON_GetObjectItemCaseSensitive(s, "title"), out->title, sizeof(out->title));
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(s, "items");
    if (!cJSON_IsArray(items)) {
        out->is_text = true;
        dash_copy_string(cJSON_GetObjectItemCaseSensitive(s, "text"), out->text, sizeof(out->text));
        return;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, items) {
        if (out->n_items == CAT_MAX_ITEMS) break;
        if (dash_copy_string(it, out->items[out->n_items], CAT_ITEM_SIZE)) out->n_items++;
    }
}

bool category_parse(const char *json, size_t len, category_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    const cJSON *sections = cJSON_GetObjectItemCaseSensitive(root, "sections");
    if (!cJSON_IsObject(root) || !cJSON_IsArray(sections)) {
        ESP_LOGW(TAG, "not a /categories response");
        cJSON_Delete(root);
        return false;
    }
    dash_copy_string(cJSON_GetObjectItemCaseSensitive(root, "id"), out->id, sizeof(out->id));
    dash_copy_string(cJSON_GetObjectItemCaseSensitive(root, "name"), out->name, sizeof(out->name));
    const cJSON *s;
    cJSON_ArrayForEach(s, sections) {
        if (out->n_sections == CAT_MAX_SECTIONS) break;
        if (cJSON_IsObject(s)) read_section(s, &out->sections[out->n_sections++]);
    }
    const cJSON *d;
    cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(root, "last7")) {
        if (out->n_last7 == 7) break;
        const cJSON *date = cJSON_GetObjectItemCaseSensitive(d, "date");
        if (!cJSON_IsString(date) || strlen(date->valuestring) != 10) continue;
        strcpy(out->last7[out->n_last7].date, date->valuestring);
        out->last7[out->n_last7].checked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(d, "checked"));
        out->n_last7++;
    }
    cJSON_Delete(root);
    return true;
}

static size_t utf8_chars(const char *s)
{
    size_t n = 0;
    for (; *s; s++) n += ((unsigned char)*s & 0xC0) != 0x80; // count lead bytes only
    return n;
}

bool category_items_are_chips(const cat_section_t *s)
{
    if (s->is_text || !s->n_items) return false;
    for (int i = 0; i < s->n_items; i++) {
        if (utf8_chars(s->items[i]) > CAT_CHIP_CHARS) return false;
    }
    return true;
}
