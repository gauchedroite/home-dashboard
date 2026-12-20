#include "wifi.h"

#include <stdlib.h>
#include <string.h>
#include "bsp/esp-bsp.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"

static const char *TAG = "wifi";

#define RETRY_FIRST_MS 1000
#define RETRY_MAX_MS 60000

static wifi_state_cb_t s_cb;
static wifi_state_t s_state = WIFI_STATE_NOT_CONFIGURED;
static EventGroupHandle_t s_events;
static volatile bool s_started;    // the stack is up
static volatile bool s_configured; // there is a network to join
#define EV_DISCONNECTED BIT0
#define EV_CONNECTED BIT1
#define EV_KICK BIT2 // network changed: connect now

static void set_state(wifi_state_t state, const char *ip)
{
    s_state = state;
    if (s_cb) s_cb(state, ip ? ip : "");
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_configured) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *e = data;
        ESP_LOGW(TAG, "disconnected, reason %d", e->reason);
        switch (e->reason) {
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
            set_state(WIFI_STATE_WRONG_PASSWORD, NULL);
            break;
        case WIFI_REASON_NO_AP_FOUND:
            set_state(WIFI_STATE_NO_NETWORK, NULL);
            break;
        default:
            // A drop after being connected, or a transient failure: keep the last
            // diagnosis if there is one, otherwise show that we are trying.
            if (s_state == WIFI_STATE_CONNECTED || s_state == WIFI_STATE_CONNECTING) {
                set_state(WIFI_STATE_CONNECTING, NULL);
            }
            break;
        }
        xEventGroupSetBits(s_events, EV_DISCONNECTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        char ip[16];
        snprintf(ip, sizeof(ip), IPSTR, IP2STR(&e->ip_info.ip));
        ESP_LOGI(TAG, "connected, IP %s", ip);
        xEventGroupSetBits(s_events, EV_CONNECTED);
        set_state(WIFI_STATE_CONNECTED, ip);
    }
}

// Reconnects after each disconnect, waiting 1 s, 2 s, 4 s … up to 60 s; a new network
// (EV_KICK) connects at once. Runs in its own task: esp_wifi_connect() is a call to the
// C6 and must not block the event loop.
static void retry_task(void *arg)
{
    uint32_t delay_ms = RETRY_FIRST_MS;
    for (;;) {
        EventBits_t bits = xEventGroupWaitBits(s_events, EV_DISCONNECTED | EV_CONNECTED | EV_KICK,
                                               pdTRUE, pdFALSE, portMAX_DELAY);
        if (bits & EV_KICK) {
            delay_ms = RETRY_FIRST_MS;
        } else if (bits & EV_CONNECTED) {
            delay_ms = RETRY_FIRST_MS;
            continue;
        } else {
            if (!s_configured) continue;
            ESP_LOGI(TAG, "retrying in %lu ms", (unsigned long)delay_ms);
            bits = xEventGroupWaitBits(s_events, EV_CONNECTED | EV_KICK, pdTRUE, pdFALSE,
                                       pdMS_TO_TICKS(delay_ms));
            if (bits & EV_CONNECTED) {
                delay_ms = RETRY_FIRST_MS;
                continue;
            }
            delay_ms = (bits & EV_KICK) ? RETRY_FIRST_MS
                       : delay_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : delay_ms * 2;
        }
        // A kick's own disconnect event comes after it: drop it, or it would retry again.
        xEventGroupClearBits(s_events, EV_DISCONNECTED);
        if (s_configured) esp_wifi_connect();
    }
}

static void fill_config(wifi_config_t *cfg, const char *ssid, const char *password)
{
    memset(cfg, 0, sizeof(*cfg));
    // Lengths were checked when settings.json was read or the field typed (32 and 64 bytes).
    memcpy(cfg->sta.ssid, ssid, strnlen(ssid, sizeof(cfg->sta.ssid)));
    memcpy(cfg->sta.password, password, strnlen(password, sizeof(cfg->sta.password)));
    cfg->sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg->sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH; // also join WPA3 and WPA2/WPA3 networks
}

#define CHECK(x)                                                         \
    do {                                                                 \
        esp_err_t err_ = (x);                                            \
        if (err_ != ESP_OK) {                                            \
            ESP_LOGE(TAG, "%s: %s", #x, esp_err_to_name(err_));          \
            set_state(WIFI_STATE_ERROR, NULL);                           \
            return false;                                                \
        }                                                                \
    } while (0)

bool wifi_start(const char *ssid, const char *password, wifi_state_cb_t cb)
{
    s_cb = cb;
    s_configured = ssid[0] != '\0';
    if (s_configured) set_state(WIFI_STATE_CONNECTING, NULL);
    else ESP_LOGI(TAG, "no SSID in settings.json: offline until one is set");

    // The C6 is powered through the IO expander; esp_hosted resets it on esp_wifi_init().
    CHECK(bsp_feature_enable(BSP_FEATURE_WIFI, true));

    // Wi-Fi credentials stay on the microSD card; NVS is only for the Wi-Fi stack itself.
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    CHECK(err);

    s_events = xEventGroupCreate();
    CHECK(esp_netif_init());
    CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(netif, "home-dashboard");
    CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    CHECK(esp_wifi_init(&init));
    CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    wifi_config_t cfg;
    fill_config(&cfg, ssid, password);
    CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));

    xTaskCreate(retry_task, "wifi_retry", 3072, NULL, 3, NULL);
    CHECK(esp_wifi_start());
    s_started = true;
    if (!s_configured) set_state(WIFI_STATE_NOT_CONFIGURED, NULL);
    return true;
}

bool wifi_set_network(const char *ssid, const char *password)
{
    if (!s_started) return false;
    ESP_LOGI(TAG, "network changed to \"%s\"", ssid);
    s_configured = false; // no reconnect to the old network in between
    esp_wifi_disconnect();
    wifi_config_t cfg;
    fill_config(&cfg, ssid, password);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) ESP_LOGW(TAG, "esp_wifi_set_config: %s", esp_err_to_name(err));
    s_configured = ssid[0] != '\0';
    set_state(s_configured ? WIFI_STATE_CONNECTING : WIFI_STATE_NOT_CONFIGURED, NULL);
    xEventGroupSetBits(s_events, EV_KICK);
    return true;
}

static int by_rssi(const void *a, const void *b)
{
    return ((const wifi_ap_record_t *)b)->rssi - ((const wifi_ap_record_t *)a)->rssi;
}

int wifi_scan(char (*ssids)[WIFI_SSID_SIZE], int max)
{
    if (!s_started) return -1;
    esp_err_t err = esp_wifi_scan_start(NULL, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan: %s", esp_err_to_name(err));
        return -1;
    }
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    wifi_ap_record_t *aps = n ? calloc(n, sizeof(*aps)) : NULL;
    if (n && !aps) {
        esp_wifi_clear_ap_list();
        return -1;
    }
    if (n && esp_wifi_scan_get_ap_records(&n, aps) != ESP_OK) n = 0;
    if (n) qsort(aps, n, sizeof(*aps), by_rssi);
    int count = 0;
    for (int i = 0; i < n && count < max; i++) {
        const char *name = (const char *)aps[i].ssid;
        if (!name[0]) continue; // hidden
        bool seen = false;
        for (int j = 0; j < count && !seen; j++) seen = strcmp(ssids[j], name) == 0;
        if (seen) continue; // same network, another access point
        snprintf(ssids[count++], WIFI_SSID_SIZE, "%s", name);
    }
    free(aps);
    ESP_LOGI(TAG, "scan: %d networks", count);
    return count;
}
