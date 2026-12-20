#include "settings.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "settings";

// settings.json is a few hundred bytes; anything far bigger is not ours.
#define MAX_FILE_SIZE (16 * 1024)

settings_t g_settings;

static void set_defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->version = 1;
    s->api.refresh_minutes = 15;
    s->display.brightness = 70;
    s->display.theme = SETTINGS_THEME_LIGHT;
    s->display.dim_after_minutes = 2;
    s->display.sleep_after_minutes = 10;
    s->audio.volume = 40;
    s->audio.tap_sound = false;
    s->input.show_button_bar = false;
    strcpy(s->time.timezone, "EST5EDT,M3.2.0,M11.1.0");
    s->time.clock_24h = true;
}

// Each reader leaves the default in place when the field is absent, and logs (then keeps
// the default) when it has the wrong type or does not fit.

static void read_int(const cJSON *obj, const char *key, int min, int max, int *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!item) return;
    if (!cJSON_IsNumber(item)) {
        ESP_LOGW(TAG, "%s: not a number, default kept", key);
        return;
    }
    double v = item->valuedouble;
    int clamped = v < min ? min : v > max ? max : (int)v;
    if (clamped != v) ESP_LOGW(TAG, "%s: %g adjusted to %d", key, v, clamped);
    *out = clamped;
}

static void read_bool(const cJSON *obj, const char *key, bool *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!item) return;
    if (!cJSON_IsBool(item)) {
        ESP_LOGW(TAG, "%s: not true/false, default kept", key);
        return;
    }
    *out = cJSON_IsTrue(item);
}

static void read_string(const cJSON *obj, const char *key, char *out, size_t size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!item) return;
    if (!cJSON_IsString(item)) {
        ESP_LOGW(TAG, "%s: not a string, default kept", key);
        return;
    }
    // Never truncate: a cut password or URL would fail in confusing ways later.
    if (strlen(item->valuestring) >= size) {
        ESP_LOGW(TAG, "%s: longer than %u bytes, default kept", key, (unsigned)(size - 1));
        return;
    }
    strcpy(out, item->valuestring);
}

// A missing section is fine (all its fields keep their defaults); a section that is not
// an object is logged and ignored.
static const cJSON *section(const cJSON *root, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (item && !cJSON_IsObject(item)) {
        ESP_LOGW(TAG, "%s: not an object, defaults kept", key);
        return NULL;
    }
    return item;
}

static void apply(const cJSON *root, settings_t *s)
{
    read_int(root, "version", 1, 1000, &s->version);

    const cJSON *wifi = section(root, "wifi");
    read_string(wifi, "ssid", s->wifi.ssid, sizeof(s->wifi.ssid));
    read_string(wifi, "password", s->wifi.password, sizeof(s->wifi.password));

    const cJSON *api = section(root, "api");
    read_string(api, "url", s->api.url, sizeof(s->api.url));
    size_t n = strlen(s->api.url);
    while (n > 0 && s->api.url[n - 1] == '/') s->api.url[--n] = '\0';
    read_int(api, "refresh_minutes", 1, 1440, &s->api.refresh_minutes);

    const cJSON *display = section(root, "display");
    read_int(display, "brightness", 10, 100, &s->display.brightness);
    char theme[8] = "";
    read_string(display, "theme", theme, sizeof(theme));
    if (strcmp(theme, "light") == 0) s->display.theme = SETTINGS_THEME_LIGHT;
    else if (strcmp(theme, "dark") == 0) s->display.theme = SETTINGS_THEME_DARK;
    else if (strcmp(theme, "auto") == 0) s->display.theme = SETTINGS_THEME_AUTO;
    else if (theme[0]) ESP_LOGW(TAG, "theme: \"%s\" unknown, default kept", theme);
    read_int(display, "dim_after_minutes", 0, 1440, &s->display.dim_after_minutes);
    read_int(display, "sleep_after_minutes", 0, 1440, &s->display.sleep_after_minutes);

    const cJSON *audio = section(root, "audio");
    read_int(audio, "volume", 0, 100, &s->audio.volume);
    read_bool(audio, "tap_sound", &s->audio.tap_sound);

    const cJSON *input = section(root, "input");
    read_bool(input, "show_button_bar", &s->input.show_button_bar);

    const cJSON *time = section(root, "time");
    read_string(time, "timezone", s->time.timezone, sizeof(s->time.timezone));
    read_bool(time, "clock_24h", &s->time.clock_24h);
}

typedef enum { FILE_OK, FILE_MISSING, FILE_INVALID } file_result_t;

static file_result_t load_file(const char *path, settings_t *s)
{
    FILE *f = fopen(path, "rb");
    if (!f) return FILE_MISSING;

    file_result_t result = FILE_INVALID;
    char *buf = NULL;
    cJSON *root = NULL;

    if (fseek(f, 0, SEEK_END) != 0) goto done;
    long size = ftell(f);
    if (size <= 0 || size > MAX_FILE_SIZE || fseek(f, 0, SEEK_SET) != 0) {
        ESP_LOGW(TAG, "%s: size %ld", path, size);
        goto done;
    }
    buf = malloc(size);
    if (!buf || fread(buf, 1, size, f) != (size_t)size) goto done;

    root = cJSON_ParseWithLength(buf, size);
    if (!cJSON_IsObject(root)) {
        ESP_LOGW(TAG, "%s: not a JSON object", path);
        goto done;
    }
    set_defaults(s);
    apply(root, s);
    result = FILE_OK;

done:
    cJSON_Delete(root);
    free(buf);
    fclose(f);
    return result;
}

// Helps spot a misnamed file (settings.json.txt) or one put in a folder.
static void log_dir(const char *dir)
{
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        ESP_LOGI(TAG, "card root: %s", e->d_name);
    }
    if (d) closedir(d);
}

settings_status_t settings_load(bool card_mounted, const char *dir, settings_t *out)
{
    set_defaults(out);
    if (!card_mounted) return SETTINGS_NO_CARD;

    char path[256];
    snprintf(path, sizeof(path), "%s/settings.json", dir);
    file_result_t main = load_file(path, out);
    if (main == FILE_OK) return SETTINGS_OK;

    snprintf(path, sizeof(path), "%s/settings.bak", dir);
    if (load_file(path, out) == FILE_OK) {
        ESP_LOGW(TAG, "settings.json %s, using settings.bak",
                 main == FILE_MISSING ? "missing" : "invalid");
        return SETTINGS_FROM_BACKUP;
    }

    if (main == FILE_MISSING) {
        log_dir(dir);
        return SETTINGS_MISSING;
    }
    return SETTINGS_INVALID;
}

// ------------------------------------------------------------------------ saving

static cJSON *put(cJSON *obj, const char *key, cJSON *item)
{
    if (cJSON_GetObjectItemCaseSensitive(obj, key)) {
        cJSON_ReplaceItemInObjectCaseSensitive(obj, key, item);
    } else {
        cJSON_AddItemToObject(obj, key, item);
    }
    return item;
}

// The section as an object, keeping its unknown fields; replaced if it was not an object.
static cJSON *put_section(cJSON *root, const char *key)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsObject(item)) return item;
    return put(root, key, cJSON_CreateObject());
}

static cJSON *read_root(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    cJSON *root = NULL;
    char *buf = malloc(MAX_FILE_SIZE);
    size_t len = buf ? fread(buf, 1, MAX_FILE_SIZE, f) : 0;
    fclose(f);
    if (len > 0 && len < MAX_FILE_SIZE) root = cJSON_ParseWithLength(buf, len);
    free(buf);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

static const char *theme_name(settings_theme_t t)
{
    switch (t) {
    case SETTINGS_THEME_DARK: return "dark";
    case SETTINGS_THEME_AUTO: return "auto";
    default: return "light";
    }
}

bool settings_save(const char *dir, const settings_t *s)
{
    char path[256], tmp[256], bak[256];
    snprintf(path, sizeof(path), "%s/settings.json", dir);
    snprintf(tmp, sizeof(tmp), "%s/settings.tmp", dir);
    snprintf(bak, sizeof(bak), "%s/settings.bak", dir);

    // Start from the current file so fields we don't know survive; an invalid file is
    // not lost either: it becomes settings.bak below.
    cJSON *root = read_root(path);
    if (!root) root = cJSON_CreateObject();
    if (!root) return false;

    put(root, "version", cJSON_CreateNumber(s->version));
    cJSON *o = put_section(root, "wifi");
    put(o, "ssid", cJSON_CreateString(s->wifi.ssid));
    put(o, "password", cJSON_CreateString(s->wifi.password));
    o = put_section(root, "api");
    put(o, "url", cJSON_CreateString(s->api.url));
    put(o, "refresh_minutes", cJSON_CreateNumber(s->api.refresh_minutes));
    o = put_section(root, "display");
    put(o, "brightness", cJSON_CreateNumber(s->display.brightness));
    put(o, "theme", cJSON_CreateString(theme_name(s->display.theme)));
    put(o, "dim_after_minutes", cJSON_CreateNumber(s->display.dim_after_minutes));
    put(o, "sleep_after_minutes", cJSON_CreateNumber(s->display.sleep_after_minutes));
    o = put_section(root, "audio");
    put(o, "volume", cJSON_CreateNumber(s->audio.volume));
    put(o, "tap_sound", cJSON_CreateBool(s->audio.tap_sound));
    o = put_section(root, "input");
    put(o, "show_button_bar", cJSON_CreateBool(s->input.show_button_bar));
    o = put_section(root, "time");
    put(o, "timezone", cJSON_CreateString(s->time.timezone));
    put(o, "clock_24h", cJSON_CreateBool(s->time.clock_24h));

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) return false;

    bool ok = false;
    FILE *f = fopen(tmp, "wb");
    if (f) {
        size_t len = strlen(text);
        ok = fwrite(text, 1, len, f) == len && fputc('\n', f) != EOF;
        ok = fclose(f) == 0 && ok;
    }
    free(text);
    if (!ok) {
        ESP_LOGW(TAG, "%s: can't write (errno %d)", tmp, errno);
        remove(tmp);
        return false;
    }
    // FAT can't rename over an existing file: make room first.
    remove(bak);
    if (rename(path, bak) != 0 && errno != ENOENT) {
        ESP_LOGW(TAG, "%s -> %s: errno %d", path, bak, errno);
    }
    if (rename(tmp, path) != 0) {
        ESP_LOGW(TAG, "%s -> %s: errno %d", tmp, path, errno);
        return false; // settings.bak holds the previous values; load() falls back to it
    }
    ESP_LOGI(TAG, "saved %s", path);
    return true;
}
