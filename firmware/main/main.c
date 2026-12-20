// home-dashboard firmware: so far proves the toolchain, the board support package, the
// display, LVGL and the microSD card work together, loads settings.json, joins Wi-Fi,
// shows the network time and fetches /dashboard.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "fonts.h"
#include "lvgl.h"
#include "api.h"
#include "clock.h"
#include "fr_format.h"
#include "settings.h"
#include "wifi.h"

static const char *TAG = "home-dashboard";

static const char *status_text(settings_status_t status)
{
    switch (status) {
    case SETTINGS_OK: return "settings.json: OK";
    case SETTINGS_FROM_BACKUP: return "Copie de secours: settings.bak";
    case SETTINGS_NO_CARD: return "Carte microSD absente";
    case SETTINGS_MISSING: return "settings.json absent";
    case SETTINGS_INVALID: return "settings.json invalide";
    }
    return "";
}

static lv_obj_t *s_wifi_label;
static lv_obj_t *s_time_label;
static lv_obj_t *s_date_label;

// Runs every second in the LVGL task (no display lock needed there).
static void on_clock_tick(lv_timer_t *timer)
{
    if (!clock_is_set()) return; // labels keep their placeholder until the first sync
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    char text[48];
    fr_format_time(text, sizeof(text), &t, g_settings.time.clock_24h);
    lv_label_set_text(s_time_label, text);
    fr_format_date(text, sizeof(text), &t);
    lv_label_set_text(s_date_label, text);
}

static void on_wifi_state(wifi_state_t state, const char *ip)
{
    char text[120];
    uint32_t color = 0xB45309;
    const char *ssid = g_settings.wifi.ssid;
    switch (state) {
    case WIFI_STATE_NOT_CONFIGURED: snprintf(text, sizeof(text), "Wi-Fi: aucun SSID dans settings.json"); break;
    case WIFI_STATE_CONNECTING: snprintf(text, sizeof(text), "Wi-Fi: connexion en cours (%s)", ssid); color = 0x1C1F23; break;
    case WIFI_STATE_CONNECTED:
        snprintf(text, sizeof(text), "Wi-Fi OK: %s, IP %s", ssid, ip);
        color = 0x0E6E63;
        api_refresh_now();
        break;
    case WIFI_STATE_WRONG_PASSWORD: snprintf(text, sizeof(text), "Wi-Fi: mot de passe refusé (%s)", ssid); break;
    case WIFI_STATE_NO_NETWORK: snprintf(text, sizeof(text), "Wi-Fi: %s introuvable", ssid); break;
    case WIFI_STATE_ERROR: snprintf(text, sizeof(text), "Wi-Fi: erreur du module C6"); break;
    }
    bsp_display_lock(0);
    lv_label_set_text(s_wifi_label, text);
    lv_obj_set_style_text_color(s_wifi_label, lv_color_hex(color), 0);
    bsp_display_unlock();
}

static lv_obj_t *s_api_label;
static lv_obj_t *s_data_label;

static const char *shift_text(const dashboard_t *d, char *buf, size_t size)
{
    switch (d->shift.type) {
    case DASH_SHIFT_DAY: snprintf(buf, size, "Jour %s – %s", d->shift.start, d->shift.end); break;
    case DASH_SHIFT_NIGHT: snprintf(buf, size, "Nuit %s – %s", d->shift.start, d->shift.end); break;
    case DASH_SHIFT_VACATION: snprintf(buf, size, "Vacances"); break;
    case DASH_SHIFT_OFF: snprintf(buf, size, "Congé"); break;
    default: snprintf(buf, size, "Quart ?"); break;
    }
    return buf;
}

// Called from the API task after each fetch (and once at boot for the cached copy).
static void on_api_update(void)
{
    static dashboard_t d; // too big for the caller's stack
    time_t fetched_at;
    api_status_t status = api_get_dashboard(&d, &fetched_at);

    // A fetch can land before SNTP has set the clock: no time to show then.
    char when[24] = "";
    if (fetched_at > 1600000000) {
        struct tm t;
        localtime_r(&fetched_at, &t);
        fr_format_time(when, sizeof(when), &t, g_settings.time.clock_24h);
    }
    char line1[192], line2[320];
    uint32_t color = 0xB45309;
    if (status == API_ONLINE) {
        snprintf(line1, sizeof(line1), when[0] ? "Serveur OK (%s)" : "Serveur OK%s", when);
        color = 0x0E6E63;
    } else if (status == API_OFFLINE && when[0]) {
        snprintf(line1, sizeof(line1), "Serveur hors ligne (données de %s)", when);
    } else if (status == API_OFFLINE) {
        snprintf(line1, sizeof(line1), "Serveur hors ligne (copie de la carte)");
    } else {
        snprintf(line1, sizeof(line1), "Serveur: en attente (%s)", g_settings.api.url);
    }

    if (status == API_NO_DATA) {
        line2[0] = '\0';
    } else {
        char weather[128] = "pas de météo", shift[40];
        if (d.has_weather && d.now.has_now) {
            snprintf(weather, sizeof(weather), "%d °C, %s", d.now.temp, d.now.text);
        }
        int n = 0;
        for (int i = 0; i < d.n_meals; i++) n += d.meals[i].n_categories;
        snprintf(line2, sizeof(line2), "%s  ·  %s  ·  %s  ·  %d repas, %d choix", d.date, weather,
                 shift_text(&d, shift, sizeof(shift)), d.n_meals, n);
    }

    bsp_display_lock(0);
    lv_label_set_text(s_api_label, line1);
    lv_obj_set_style_text_color(s_api_label, lv_color_hex(color), 0);
    lv_label_set_text(s_data_label, line2);
    bsp_display_unlock();
}

static lv_obj_t *add_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                           uint32_t color, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    return label;
}

void app_main(void)
{
    // settings.json lives at the root of the microSD card (see firmware/README.md).
    // Never block on it: without a card or a valid file, run on defaults.
    bool card = bsp_sdcard_mount() == ESP_OK;
    if (!card) ESP_LOGW(TAG, "microSD card not mounted");
    settings_status_t status = settings_load(card, BSP_SD_MOUNT_POINT, &g_settings);
    ESP_LOGI(TAG, "settings: %s", status_text(status));
    ESP_LOGI(TAG, "wifi.ssid=\"%s\" api.url=\"%s\" brightness=%d tz=\"%s\"",
             g_settings.wifi.ssid, g_settings.api.url, g_settings.display.brightness,
             g_settings.time.timezone);

    setenv("TZ", g_settings.time.timezone, 1);
    tzset();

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

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xF3F1EC), 0);
    // Children inherit it: LVGL's built-in fonts have no accents.
    lv_obj_set_style_text_font(scr, &font_fr_20, 0);

    s_time_label = add_label(scr, "-- h --", &font_fr_44, 0x1C1F23, -230);
    s_date_label = add_label(scr, "Heure non synchronisée", &font_fr_28, 0x5B6168, -180);
    lv_timer_create(on_clock_tick, 1000, NULL);

    add_label(scr, "home-dashboard", &font_fr_bold_28, 0x1C1F23, -80);
    add_label(scr, status_text(status), &font_fr_28,
              status == SETTINGS_OK ? 0x0E6E63 : 0xB45309, 0);

    s_wifi_label = add_label(scr, "Wi-Fi", &font_fr_28, 0x1C1F23, 60);
    s_api_label = add_label(scr, "Serveur", &font_fr_28, 0x1C1F23, 110);
    s_data_label = add_label(scr, "", &font_fr_28, 0x5B6168, 160);
    // Every character class the fr-CA fonts add, plus LVGL icons: check them on screen.
    add_label(scr, "Œufs, crème brûlée, « ½ tasse » – août… ‹ › l’été • -4 °C  "
                   LV_SYMBOL_WIFI " " LV_SYMBOL_SETTINGS " " LV_SYMBOL_OK,
              &font_fr_20, 0x1C1F23, 230);

    bsp_display_unlock();

    // Before Wi-Fi: shows the copy saved on the card right away, then waits for Wi-Fi.
    api_start(g_settings.api.url, g_settings.api.refresh_minutes, card, on_api_update);
    on_api_update();

    // After the screen is up, so a slow or silent C6 never leaves it blank.
    if (wifi_start(g_settings.wifi.ssid, g_settings.wifi.password, on_wifi_state)) {
        clock_start();
    }
}
