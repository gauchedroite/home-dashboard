#include "api.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "api";

#define MAX_BODY (64 * 1024) // a real /dashboard is under 2 KB
#define TIMEOUT_MS 10000
#define RETRY_MS 60000 // after a failed fetch, unless the refresh rate is shorter
#define CACHE_DIR BSP_SD_MOUNT_POINT "/cache"
#define CACHE_FILE CACHE_DIR "/dashboard.json"
#define CACHE_TMP CACHE_DIR "/dashboard.tmp"

static char s_url[160];
static uint32_t s_refresh_ms;
static bool s_card;
static api_update_cb_t s_cb;
static TaskHandle_t s_task;

static SemaphoreHandle_t s_lock;
static dashboard_t s_dash; // guarded by s_lock
static api_status_t s_status = API_NO_DATA;
static time_t s_fetched_at;

static dashboard_t s_parsed; // only touched by the API task (and api_start before it)
static char *s_body;         // MAX_BODY + 1 bytes, in PSRAM
static uint32_t s_cache_crc;

static void publish(const dashboard_t *d, api_status_t status, time_t fetched_at)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (d) s_dash = *d;
    s_status = status;
    if (fetched_at) s_fetched_at = fetched_at;
    xSemaphoreGive(s_lock);
    if (s_cb) s_cb();
}

// Returns the body length, or -1. The body is NUL-terminated in s_body.
static int fetch(void)
{
    esp_http_client_config_t cfg = {
        .url = s_url,
        .timeout_ms = TIMEOUT_MS,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;

    int len = -1;
    int64_t t0 = esp_timer_get_time();
    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "%s: %s", s_url, esp_err_to_name(err));
        goto done;
    }
    esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        ESP_LOGW(TAG, "%s: HTTP %d", s_url, status);
        goto done;
    }
    int total = 0;
    for (;;) {
        int n = esp_http_client_read(client, s_body + total, MAX_BODY - total);
        if (n < 0) {
            ESP_LOGW(TAG, "%s: read failed", s_url);
            goto done;
        }
        if (n == 0) break;
        total += n;
        if (total == MAX_BODY) {
            ESP_LOGW(TAG, "%s: body over %d bytes", s_url, MAX_BODY);
            goto done;
        }
    }
    s_body[total] = '\0';
    len = total;
    ESP_LOGI(TAG, "%s: %d bytes in %lld ms", s_url, len, (esp_timer_get_time() - t0) / 1000);

done:
    esp_http_client_cleanup(client);
    return len;
}

// Writes a new file then swaps it in, so a power cut never leaves half a file. Skipped
// when the body is the same as the cached one (saves card writes).
static void save_cache(int len)
{
    if (!s_card) return;
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)s_body, len);
    if (crc == s_cache_crc) return;

    if (mkdir(CACHE_DIR, 0775) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "mkdir %s: errno %d", CACHE_DIR, errno);
        return;
    }
    FILE *f = fopen(CACHE_TMP, "wb");
    if (!f) {
        ESP_LOGW(TAG, "can't write %s", CACHE_TMP);
        return;
    }
    bool ok = fwrite(s_body, 1, len, f) == (size_t)len;
    ok = (fclose(f) == 0) && ok;
    // FAT can't rename over an existing file.
    if (ok) {
        remove(CACHE_FILE);
        ok = rename(CACHE_TMP, CACHE_FILE) == 0;
    }
    if (ok) s_cache_crc = crc;
    else ESP_LOGW(TAG, "can't save %s", CACHE_FILE);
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
        publish(&s_parsed, API_OFFLINE, 0);
    } else {
        ESP_LOGW(TAG, "%s unreadable, ignored", CACHE_FILE);
    }
}

static void api_task(void *arg)
{
    // Nothing to try before Wi-Fi is up: wait for api_refresh_now().
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);

        int len = fetch();
        if (len > 0 && dashboard_parse(s_body, len, &s_parsed)) {
            publish(&s_parsed, API_ONLINE, time(NULL));
            save_cache(len);
            wait = pdMS_TO_TICKS(s_refresh_ms);
        } else {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            api_status_t status = s_status == API_NO_DATA ? API_NO_DATA : API_OFFLINE;
            xSemaphoreGive(s_lock);
            publish(NULL, status, 0);
            wait = pdMS_TO_TICKS(s_refresh_ms < RETRY_MS ? s_refresh_ms : RETRY_MS);
        }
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
    if (s_card) load_cache();

    if (!base_url[0]) {
        ESP_LOGW(TAG, "no api.url in settings.json: the dashboard is never fetched");
        return;
    }
    snprintf(s_url, sizeof(s_url), "%s/dashboard", base_url);
    xTaskCreate(api_task, "api", 6144, NULL, 4, &s_task);
}

void api_refresh_now(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}

api_status_t api_get_dashboard(dashboard_t *out, time_t *fetched_at)
{
    if (!s_lock) return API_NO_DATA;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_dash;
    *fetched_at = s_fetched_at;
    api_status_t status = s_status;
    xSemaphoreGive(s_lock);
    return status;
}
