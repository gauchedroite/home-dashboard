// home-dashboard firmware: loads settings.json from the microSD card, joins Wi-Fi, sets
// the clock, and shows Accueil with the meals of the day from the API (firmware/README.md).
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "api.h"
#include "bsp/esp-bsp.h"
#include "clock.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "intake.h"
#include "lvgl.h"
#include "settings.h"
#include "ui_home.h"
#include "wifi.h"

static const char *TAG = "home-dashboard";

static const char *s_settings_problem; // NULL when settings.json was read
static const char *s_wifi_problem;     // NULL when connected

// The banner names one cause: settings first, since nothing else can work without them.
static void update_problem(void)
{
    ui_home_set_problem(s_settings_problem ? s_settings_problem : s_wifi_problem);
}

static void on_wifi_state(wifi_state_t state, const char *ip)
{
    switch (state) {
    case WIFI_STATE_NOT_CONFIGURED: s_wifi_problem = "Wi-Fi non configuré dans settings.json"; break;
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

void app_main(void)
{
    // esp_hosted's SDIO buffers take most internal RAM before app_main: keep an eye on it.
    ESP_LOGI(TAG, "free internal RAM at start: %u KB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));

    // settings.json lives at the root of the microSD card (see firmware/README.md).
    // Never block on it: without a card or a valid file, run on defaults.
    bool card = bsp_sdcard_mount() == ESP_OK;
    if (!card) ESP_LOGW(TAG, "microSD card not mounted");
    settings_status_t status = settings_load(card, BSP_SD_MOUNT_POINT, &g_settings);
    switch (status) {
    case SETTINGS_OK: break;
    case SETTINGS_FROM_BACKUP: ESP_LOGW(TAG, "settings.json unreadable: settings.bak used"); break;
    case SETTINGS_NO_CARD: s_settings_problem = "Carte microSD absente"; break;
    case SETTINGS_MISSING: s_settings_problem = "settings.json absent de la carte"; break;
    case SETTINGS_INVALID: s_settings_problem = "settings.json invalide"; break;
    }
    if (!s_settings_problem && !g_settings.api.url[0]) {
        s_settings_problem = "Adresse du serveur absente de settings.json";
    }
    ESP_LOGI(TAG, "wifi.ssid=\"%s\" api.url=\"%s\" brightness=%d tz=\"%s\"",
             g_settings.wifi.ssid, g_settings.api.url, g_settings.display.brightness,
             g_settings.time.timezone);

    setenv("TZ", g_settings.time.timezone, 1);
    tzset();

    // Before the screen: Accueil's first draw shows the cached day with unsent changes.
    intake_init(card);
    api_start(g_settings.api.url, g_settings.api.refresh_minutes, card, ui_home_refresh);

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
    bsp_display_brightness_set(g_settings.display.brightness);

    bsp_display_lock(0);
    bsp_display_rotate(disp, LV_DISPLAY_ROTATION_90);
    ui_home_create(lv_screen_active());
    bsp_display_unlock();
    update_problem();

    // After the screen is up, so a slow or silent C6 never leaves it blank.
    if (wifi_start(g_settings.wifi.ssid, g_settings.wifi.password, on_wifi_state)) {
        clock_start();
    }
}
