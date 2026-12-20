// Wi-Fi station through the ESP32-C6 (esp_hosted over SDIO, esp_wifi_remote).
// Connects to the network from settings.json and keeps reconnecting on its own.
#pragma once

#include <stdbool.h>

typedef enum {
    WIFI_STATE_NOT_CONFIGURED, // wifi.ssid empty: stay offline
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,      // has an IP address
    WIFI_STATE_WRONG_PASSWORD, // still retrying
    WIFI_STATE_NO_NETWORK,     // SSID not seen; still retrying
    WIFI_STATE_ERROR,          // the C6 did not answer or Wi-Fi did not start: no retry
} wifi_state_t;

// Called on every state change, from the Wi-Fi event task (not the LVGL task).
// ip is "a.b.c.d" when connected, "" otherwise.
typedef void (*wifi_state_cb_t)(wifi_state_t state, const char *ip);

// Powers the C6 and starts connecting. Returns at once when ssid is empty. Otherwise
// blocks until the C6 answers (a few seconds), then connects in the background.
// Returns true when the network stack is up (connected or still trying).
bool wifi_start(const char *ssid, const char *password, wifi_state_cb_t cb);
