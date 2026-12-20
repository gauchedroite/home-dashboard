// Wi-Fi station through the ESP32-C6 (esp_hosted over SDIO, esp_wifi_remote).
// Connects to the network from settings.json and keeps reconnecting on its own. The
// network can be changed (and scanned for) while running, from Paramètres.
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

// Powers the C6 and starts the Wi-Fi stack; blocks until the C6 answers (a few seconds),
// then connects in the background, unless ssid is empty (WIFI_STATE_NOT_CONFIGURED).
// Returns true when the network stack is up, even with no network to join.
bool wifi_start(const char *ssid, const char *password, wifi_state_cb_t cb);

// Joins another network (or, with an empty ssid, none), at once. Any task.
// False when the stack is not up (wifi_start failed).
bool wifi_set_network(const char *ssid, const char *password);

#define WIFI_SSID_SIZE 33

// Looks for networks; blocks a few seconds. Fills up to max names, strongest first,
// without hidden networks or repeats. Returns how many, or -1 when the scan failed
// (stack not up, or the C6 is busy connecting: try again). Not from the LVGL task.
int wifi_scan(char (*ssids)[WIFI_SSID_SIZE], int max);
