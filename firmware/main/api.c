#include "api.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "bsp/esp-bsp.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fr_format.h"
#include "category.h"
#include "history.h"
#include "intake.h"

static const char *TAG = "api";

#define MAX_BODY (64 * 1024) // a real /dashboard is under 2 KB
#define TIMEOUT_MS 10000
#define RETRY_MS 60000 // after a failure, unless the refresh rate is shorter
#define CACHE_DIR BSP_SD_MOUNT_POINT "/cache"
#define CACHE_FILE CACHE_DIR "/dashboard.json"
#define CACHE_TMP CACHE_DIR "/dashboard.tmp"
#define SCHED_FILE CACHE_DIR "/schedule.json"
#define SCHED_TMP CACHE_DIR "/schedule.tmp"
#define HIST_FILE CACHE_DIR "/history.json"
#define HIST_TMP CACHE_DIR "/history.tmp"

static char s_base[128];          // the API task's copy, taken at the start of each pass
static char s_base_next[128];     // set by api_set_server(); guarded by s_lock
static volatile uint32_t s_refresh_ms;
static bool s_card;
static api_update_cb_t s_cb;
static TaskHandle_t s_task;

static SemaphoreHandle_t s_lock; // guards everything down to s_dash_today
static char s_view[11];          // day asked for by the UI; "" = today
static char s_today[11];         // the server's today, from the last fetch without date
EXT_RAM_BSS_ATTR static dashboard_t s_dash; // the day on screen (PSRAM: internal RAM is tight)
static api_status_t s_status = API_NO_DATA;
static time_t s_fetched_at;
static bool s_dash_today;

EXT_RAM_BSS_ATTR static dashboard_t s_parsed; // only touched by the API task (and api_start before it)
static char *s_body;         // MAX_BODY + 1 bytes, in PSRAM
static uint32_t s_cache_crc;

// Horaire: this week and next, from GET /schedule. Guarded by s_lock.
EXT_RAM_BSS_ATTR static schedule_t s_sched;
static api_status_t s_sched_status = API_NO_DATA;
EXT_RAM_BSS_ATTR static schedule_t s_sched_parsed; // API task only
static uint32_t s_sched_crc;

static void notify_ui(void)
{
    if (s_cb) s_cb();
}

// One HTTP request. Returns the status code, or -1 when the server can't be reached.
// With buf, a 200 body is stored there NUL-terminated (at most cap - 1 bytes) and *len set.
static int request_into(esp_http_client_method_t method, const char *url, const char *body,
                        char *buf, int cap, int *len)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = TIMEOUT_MS,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;

    int status = -1;
    int body_len = body ? strlen(body) : 0;
    if (body) esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_err_t err = esp_http_client_open(client, body_len);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "%s: %s", url, esp_err_to_name(err));
        goto done;
    }
    if (body_len && esp_http_client_write(client, body, body_len) != body_len) {
        ESP_LOGW(TAG, "%s: write failed", url);
        goto done;
    }
    esp_http_client_fetch_headers(client);
    status = esp_http_client_get_status_code(client);
    if (!buf || status != 200) goto done;

    int total = 0;
    for (;;) {
        int n = esp_http_client_read(client, buf + total, cap - 1 - total);
        if (n < 0 || total + n == cap - 1) {
            ESP_LOGW(TAG, "%s: body unreadable or over %d bytes", url, cap - 2);
            status = -1;
            goto done;
        }
        if (n == 0) break;
        total += n;
    }
    buf[total] = '\0';
    *len = total;

done:
    esp_http_client_cleanup(client);
    return status;
}

// The API task's requests: bodies go to s_body.
static int request(esp_http_client_method_t method, const char *url, const char *body,
                   bool read_body, int *len)
{
    return request_into(method, url, body, read_body ? s_body : NULL, MAX_BODY + 1, len);
}

// Appends text to a URL, percent-encoding anything but letters, digits and "-_.~".
static void append_encoded(char *url, size_t size, const char *text)
{
    size_t n = strlen(url);
    for (; *text && n + 4 < size; text++) {
        unsigned char c = *text;
        if (isalnum(c) || strchr("-_.~", c)) {
            url[n++] = c;
        } else {
            n += snprintf(url + n, size - n, "%%%02X", c);
        }
    }
    url[n] = '\0';
}

// Sends queued checkbox changes, oldest first. Returns false when the server can't be
// reached (the rest stays queued). A 4xx answer drops the change: resending won't help.
static bool send_pending(void)
{
    intake_change_t c;
    while (intake_peek(&c)) {
        char url[256];
        snprintf(url, sizeof(url), "%s/intake/", s_base);
        append_encoded(url, sizeof(url), c.date);
        strlcat(url, "/", sizeof(url));
        append_encoded(url, sizeof(url), c.meal);
        strlcat(url, "/", sizeof(url));
        append_encoded(url, sizeof(url), c.category);

        int status = request(HTTP_METHOD_PUT, url, c.checked ? "{\"checked\":true}" : "{\"checked\":false}",
                             false, NULL);
        if (status < 0 || status >= 500) return false;
        if (status >= 300) ESP_LOGW(TAG, "%s: HTTP %d, change dropped", url, status);
        else ESP_LOGI(TAG, "%s/%s/%s = %s", c.date, c.meal, c.category, c.checked ? "true" : "false");
        intake_done(&c);
    }
    return true;
}

// Writes buf to a new file then swaps it in, so a power cut never leaves half a file.
// Skipped when the body is the same as the cached one (saves card writes).
static void save_file(const char *file, const char *tmp, uint32_t *saved_crc, const char *buf, int len)
{
    if (!s_card) return;
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)buf, len);
    if (crc == *saved_crc) return;

    if (mkdir(CACHE_DIR, 0775) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "mkdir %s: errno %d", CACHE_DIR, errno);
        return;
    }
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        ESP_LOGW(TAG, "can't write %s", tmp);
        return;
    }
    bool ok = fwrite(buf, 1, len, f) == (size_t)len;
    ok = (fclose(f) == 0) && ok;
    if (ok) {
        remove(file); // FAT can't rename over an existing file
        ok = rename(tmp, file) == 0;
    }
    if (ok) *saved_crc = crc;
    else ESP_LOGW(TAG, "can't save %s", file);
}

static void save_cache(int len) { save_file(CACHE_FILE, CACHE_TMP, &s_cache_crc, s_body, len); }

// Reads a cached file into buf (cap bytes). Returns its length, 0 if missing or too big.
static int read_file_into(const char *file, char *buf, int cap)
{
    FILE *f = fopen(file, "rb");
    if (!f) return 0;
    size_t len = fread(buf, 1, cap - 1, f);
    fclose(f);
    if (len == 0 || len >= (size_t)cap - 1) return 0;
    buf[len] = '\0';
    return (int)len;
}

static int read_file(const char *file) { return read_file_into(file, s_body, MAX_BODY + 1); }

static void load_schedule_cache(void)
{
    int len = read_file(SCHED_FILE);
    if (len > 0 && schedule_parse(s_body, len, &s_sched_parsed)) {
        // Weeks started on Monday before December 2026: such a file would sit one column
        // off under the weekday names. Skip it; the next fetch replaces it.
        struct tm t;
        if (!fr_parse_date(s_sched_parsed.days[0].date, &t) || t.tm_wday != 0) {
            ESP_LOGI(TAG, "cached schedule from %s does not start on a Sunday: skipped",
                     s_sched_parsed.days[0].date);
            return;
        }
        s_sched_crc = esp_rom_crc32_le(0, (const uint8_t *)s_body, len);
        s_sched = s_sched_parsed;
        s_sched_status = API_OFFLINE;
        ESP_LOGI(TAG, "cached schedule from %s loaded", s_sched.days[0].date);
    }
}

// This week and next. Needs the server's today (s_today), learned from /dashboard.
static bool fetch_schedule(void)
{
    char today[sizeof(s_today)], from[11];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(today, s_today);
    xSemaphoreGive(s_lock);
    fr_week_start(today, from);
    if (!from[0]) return false;

    char url[192];
    snprintf(url, sizeof(url), "%s/schedule?from=%s&days=%d", s_base, from, SCHED_DAYS);
    int len = 0;
    int status = request(HTTP_METHOD_GET, url, NULL, true, &len);
    if (status != 200 || !schedule_parse(s_body, len, &s_sched_parsed)) {
        if (status > 0) ESP_LOGW(TAG, "%s: HTTP %d", url, status);
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_sched = s_sched_parsed;
    s_sched_status = API_ONLINE;
    xSemaphoreGive(s_lock);
    save_file(SCHED_FILE, SCHED_TMP, &s_sched_crc, s_body, len);
    return true;
}

static void load_cache(void)
{
    FILE *f = fopen(CACHE_FILE, "rb");
    if (!f) return;
    size_t len = fread(s_body, 1, MAX_BODY, f);
    fclose(f);
    if (len > 0 && len < MAX_BODY && dashboard_parse(s_body, len, &s_parsed)) {
        s_cache_crc = esp_rom_crc32_le(0, (const uint8_t *)s_body, len);
        ESP_LOGI(TAG, "cached dashboard for %s loaded", s_parsed.date);
        s_dash = s_parsed;
        s_status = API_OFFLINE;
        s_dash_today = true; // as far as we know: it was today when saved
    } else {
        ESP_LOGW(TAG, "%s unreadable, ignored", CACHE_FILE);
    }
}

// Fetches the day asked for. Returns false when the server can't be reached.
static bool fetch_dashboard(void)
{
    char view[sizeof(s_view)];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(view, s_view);
    xSemaphoreGive(s_lock);

    char url[192];
    snprintf(url, sizeof(url), "%s/dashboard%s%s", s_base, view[0] ? "?date=" : "", view);
    int64_t t0 = esp_timer_get_time();
    int len = 0;
    int status = request(HTTP_METHOD_GET, url, NULL, true, &len);
    if (status != 200 || !dashboard_parse(s_body, len, &s_parsed)) {
        if (status > 0) ESP_LOGW(TAG, "%s: HTTP %d", url, status);
        return false;
    }
    ESP_LOGI(TAG, "%s: %d bytes in %lld ms", url, len, (esp_timer_get_time() - t0) / 1000);

    bool today = !view[0];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool current = strcmp(view, s_view) == 0; // not if the UI moved to another day meanwhile
    if (current) {
        if (today) strcpy(s_today, s_parsed.date);
        s_dash = s_parsed;
        s_status = API_ONLINE;
        s_fetched_at = time(NULL);
        s_dash_today = today || strcmp(s_parsed.date, s_today) == 0;
    }
    xSemaphoreGive(s_lock);
    if (current && today) save_cache(len);
    return true;
}

static void api_task(void *arg)
{
    // Nothing to try before Wi-Fi is up: wait for api_refresh_now().
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        strcpy(s_base, s_base_next);
        xSemaphoreGive(s_lock);
        if (!s_base[0]) { // no server set: wait for api_set_server()
            wait = portMAX_DELAY;
            continue;
        }

        // Changes first: the fetch that follows then already includes them.
        bool sent = send_pending();
        bool fetched = sent && fetch_dashboard();
        // Horaire's data rides along: one small request, and its cache stays fresh.
        bool sched = fetched && fetch_schedule();
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (!fetched && s_status == API_ONLINE) s_status = API_OFFLINE;
        if (!sched && s_sched_status == API_ONLINE) s_sched_status = API_OFFLINE;
        xSemaphoreGive(s_lock);
        notify_ui();
        uint32_t retry = s_refresh_ms < RETRY_MS ? s_refresh_ms : RETRY_MS;
        wait = pdMS_TO_TICKS(fetched ? s_refresh_ms : retry);
    }
}

void api_start(const char *base_url, int refresh_minutes, bool card_mounted, api_update_cb_t cb)
{
    s_lock = xSemaphoreCreateMutex();
    s_cb = cb;
    s_card = card_mounted;
    s_refresh_ms = (uint32_t)refresh_minutes * 60 * 1000;
    s_body = heap_caps_malloc(MAX_BODY + 1, MALLOC_CAP_SPIRAM);
    if (!s_lock || !s_body) {
        ESP_LOGE(TAG, "out of memory");
        return;
    }
    if (s_card) {
        load_cache();
        load_schedule_cache();
    }

    if (!base_url[0]) ESP_LOGW(TAG, "no api.url in settings.json: nothing fetched until one is set");
    snprintf(s_base_next, sizeof(s_base_next), "%s", base_url);
    xTaskCreate(api_task, "api", 6144, NULL, 4, &s_task);
}

void api_set_server(const char *base_url)
{
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_base_next, sizeof(s_base_next), "%s", base_url);
    xSemaphoreGive(s_lock);
    api_refresh_now();
}

void api_set_refresh(int minutes)
{
    s_refresh_ms = (uint32_t)minutes * 60 * 1000;
    api_refresh_now(); // the task's next wait uses the new rate
}

int api_test(const char *base_url, int *ms)
{
    char url[192];
    snprintf(url, sizeof(url), "%s/dashboard", base_url);
    int64_t t0 = esp_timer_get_time();
    int len = 0;
    int status = request(HTTP_METHOD_GET, url, NULL, false, &len); // body not read: s_body is the task's
    *ms = (int)((esp_timer_get_time() - t0) / 1000);
    return status;
}

void api_refresh_now(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}

void api_show_date(const char *date)
{
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool today = !date || !date[0] || strcmp(date, s_today) == 0;
    snprintf(s_view, sizeof(s_view), "%s", today ? "" : date);
    xSemaphoreGive(s_lock);
    api_refresh_now();
}

void api_get_dashboard(dashboard_t *out, api_info_t *info)
{
    memset(info, 0, sizeof(*info));
    if (!s_lock) {
        memset(out, 0, sizeof(*out));
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_dash;
    info->status = s_status;
    info->fetched_at = s_fetched_at;
    info->is_today = s_dash_today;
    xSemaphoreGive(s_lock);
    intake_overlay(out);
}

void api_get_schedule(schedule_t *out, api_status_t *status, char today[11])
{
    if (!s_lock) {
        memset(out, 0, sizeof(*out));
        *status = API_NO_DATA;
        today[0] = '\0';
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_sched;
    *status = s_sched_status;
    strcpy(today, s_today);
    xSemaphoreGive(s_lock);
}

bool api_fetch_category(const char *category_id, const char *date, category_t *out)
{
    char base[sizeof(s_base_next)];
    if (!s_lock) return false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(base, s_base_next);
    xSemaphoreGive(s_lock);
    if (!base[0]) return false;

    char url[256];
    snprintf(url, sizeof(url), "%s/categories/", base);
    append_encoded(url, sizeof(url), category_id);
    strlcat(url, "?date=", sizeof(url));
    append_encoded(url, sizeof(url), date);

    const int cap = 32 * 1024; // a category is a few KB
    char *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!buf) return false;
    int len = 0;
    int status = request_into(HTTP_METHOD_GET, url, NULL, buf, cap, &len);
    bool ok = status == 200 && category_parse(buf, len, out);
    if (status > 0 && status != 200) ESP_LOGW(TAG, "%s: HTTP %d", url, status);
    free(buf);
    return ok;
}

void api_today(char out[11])
{
    out[0] = '\0';
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(out, s_today);
    xSemaphoreGive(s_lock);
}

api_status_t api_fetch_history(const char *to, history_t *out)
{
    static uint32_t s_hist_crc; // only one Historique fetch runs at a time
    char base[sizeof(s_base_next)], today[sizeof(s_today)];
    if (!s_lock) return API_NO_DATA;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(base, s_base_next);
    strcpy(today, s_today);
    xSemaphoreGive(s_lock);
    bool this_week = today[0] && !strcmp(to, today); // the one week kept on the card

    const int cap = 32 * 1024;
    char *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!buf) return API_NO_DATA;
    api_status_t result = API_NO_DATA;
    if (base[0]) {
        char url[256];
        snprintf(url, sizeof(url), "%s/history?days=%d&to=", base, HIST_DAYS);
        append_encoded(url, sizeof(url), to);
        int len = 0;
        int status = request_into(HTTP_METHOD_GET, url, NULL, buf, cap, &len);
        if (status == 200 && history_parse(buf, len, out)) {
            if (this_week) save_file(HIST_FILE, HIST_TMP, &s_hist_crc, buf, len);
            result = API_ONLINE;
        } else if (status > 0) {
            ESP_LOGW(TAG, "%s: HTTP %d", url, status);
        }
    }
    if (result == API_NO_DATA && (this_week || !today[0]) && s_card) {
        // Offline: the card's copy, if it is the week asked for.
        int len = read_file_into(HIST_FILE, buf, cap);
        if (len && history_parse(buf, len, out) && !strcmp(out->dates[HIST_DAYS - 1], to)) {
            result = API_OFFLINE;
        }
    }
    free(buf);
    return result;
}
