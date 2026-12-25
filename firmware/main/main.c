// home-dashboard firmware: loads settings.json from the microSD card, joins Wi-Fi, sets
// the clock, and shows Accueil with the meals of the day from the API (firmware/README.md).
// Paramètres changes come back here (app.h) to be saved and applied.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "api.h"
#include "app.h"
#include "battery.h"
#include "bsp/esp-bsp.h"
#include "clock.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "intake.h"
#include "lvgl.h"
#include "power.h"
#include "settings.h"
#include "ui_home.h"
#include "ui_schedule.h"
#include "ui_settings.h"
#include "wifi.h"

static const char *TAG = "home-dashboard";

static bool s_card;                    // microSD card mounted
static const char *s_settings_problem; // NULL when settings.json was read (or saved since)
static const char *s_wifi_problem;     // NULL when connected

// The banner names one cause: settings first, since nothing else can work without them.
static void update_problem(void)
{
    const char *p = s_settings_problem;
    if (!p && !g_settings.api.url[0]) p = "Adresse du serveur non configurée (Paramètres)";
    ui_home_set_problem(p ? p : s_wifi_problem);
}

static void on_wifi_state(wifi_state_t state, const char *ip)
{
    ui_settings_set_wifi(state, ip);
    switch (state) {
    case WIFI_STATE_NOT_CONFIGURED: s_wifi_problem = "Wi-Fi non configuré (Paramètres)"; break;
    case WIFI_STATE_CONNECTING: s_wifi_problem = "Wi-Fi : connexion en cours"; break;
    case WIFI_STATE_WRONG_PASSWORD: s_wifi_problem = "Wi-Fi : mot de passe refusé"; break;
    case WIFI_STATE_NO_NETWORK: s_wifi_problem = "Wi-Fi : réseau introuvable"; break;
    case WIFI_STATE_ERROR: s_wifi_problem = "Wi-Fi : erreur du module"; break;
    case WIFI_STATE_CONNECTED:
        s_wifi_problem = NULL;
        api_refresh_now();
        break;
    }
    update_problem();
}

// wifi_set_network() talks to the C6 (tens of ms or more): not from the LVGL task.
static void set_network_task(void *arg)
{
    settings_t *copy = arg;
    wifi_set_network(copy->wifi.ssid, copy->wifi.password);
    free(copy);
    vTaskDelete(NULL);
}

// After each API pass (API task): both screens that show its data.
static void on_api_update(void)
{
    ui_home_refresh();
    ui_schedule_refresh();
}

bool app_settings_changed(unsigned changes)
{
    bool saved = s_card && settings_save(BSP_SD_MOUNT_POINT, &g_settings);
    if (saved) s_settings_problem = NULL; // settings.json now exists and is valid

    if (changes & CHANGED_WIFI) {
        settings_t *copy = malloc(sizeof(*copy));
        if (copy) {
            *copy = g_settings;
            if (xTaskCreate(set_network_task, "wifi_set", 4096, copy, 3, NULL) != pdPASS) free(copy);
        }
    }
    if (changes & CHANGED_SERVER) api_set_server(g_settings.api.url);
    if (changes & CHANGED_REFRESH) api_set_refresh(g_settings.api.refresh_minutes);
    if (changes & CHANGED_DISPLAY) power_apply();
    if (changes & CHANGED_TIME) {
        setenv("TZ", g_settings.time.timezone, 1);
        tzset();
        ui_home_refresh(); // dates and shift hours
    }
    update_problem();
    return saved;
}

void app_main(void)
{
    // esp_hosted's SDIO buffers take most internal RAM before app_main: keep an eye on it.
    ESP_LOGI(TAG, "free internal RAM at start: %u KB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));

    // settings.json lives at the root of the microSD card (see firmware/README.md).
    // Never block on it: without a card or a valid file, run on defaults.
    bool card = s_card = bsp_sdcard_mount() == ESP_OK;
    if (!card) ESP_LOGW(TAG, "microSD card not mounted");
    settings_status_t status = settings_load(card, BSP_SD_MOUNT_POINT, &g_settings);
    switch (status) {
    case SETTINGS_OK: break;
    case SETTINGS_FROM_BACKUP: ESP_LOGW(TAG, "settings.json unreadable: settings.bak used"); break;
    case SETTINGS_NO_CARD: s_settings_problem = "Carte microSD absente"; break;
    case SETTINGS_MISSING: s_settings_problem = "settings.json absent de la carte"; break;
    case SETTINGS_INVALID: s_settings_problem = "settings.json invalide"; break;
    }
    ESP_LOGI(TAG, "wifi.ssid=\"%s\" api.url=\"%s\" brightness=%d tz=\"%s\"",
             g_settings.wifi.ssid, g_settings.api.url, g_settings.display.brightness,
             g_settings.time.timezone);

    setenv("TZ", g_settings.time.timezone, 1);
    tzset();

    // Before the screen: Accueil's first draw shows the cached day with unsent changes.
    intake_init(card);
    api_start(g_settings.api.url, g_settings.api.refresh_minutes, card, on_api_update);

    // The panel is 720x1280 portrait natively; the app runs in landscape (1280x720).
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * 64,
        .double_buffer = true,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .sw_rotate = true,
        },
    };
    lv_display_t *disp = bsp_display_start_with_config(&cfg);

    bsp_display_lock(0);
    bsp_display_rotate(disp, LV_DISPLAY_ROTATION_90);
    power_start(); // brightness, then dim and off when idle
    ui_home_create(lv_screen_active());
    bsp_display_unlock();
    update_problem();
    battery_start(); // after the display: shares its I2C bus

    // After the screen is up, so a slow or silent C6 never leaves it blank.
    if (wifi_start(g_settings.wifi.ssid, g_settings.wifi.password, on_wifi_state)) {
        clock_start();
    }
}
