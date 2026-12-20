#include "clock.h"

#include <sys/time.h>
#include <time.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"

static const char *TAG = "clock";

static volatile bool s_set;

// Runs in the lwIP task after each sync (first one, then hourly).
static void on_sync(struct timeval *tv)
{
    s_set = true;
    struct tm t;
    localtime_r(&tv->tv_sec, &t);
    char text[32];
    strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S %Z", &t);
    ESP_LOGI(TAG, "time set: %s", text);
}

// SNTP sent before the network is up fails and lwIP waits a long time to retry, so
// (re)start it each time Wi-Fi gets an address.
static void on_got_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    ESP_LOGI(TAG, "network up: asking pool.ntp.org");
    esp_err_t err = esp_netif_sntp_start();
    if (err != ESP_OK) ESP_LOGE(TAG, "SNTP not started: %s", esp_err_to_name(err));
}

void clock_start(void)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    cfg.start = false;
    cfg.sync_cb = on_sync;
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, NULL);
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "SNTP not set up: %s", esp_err_to_name(err));
}

bool clock_is_set(void)
{
    return s_set;
}
