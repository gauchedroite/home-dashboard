// home-dashboard firmware: so far proves the toolchain, the board support package, the
// display, LVGL and the microSD card work together, loads settings.json, joins Wi-Fi and
// shows the network time.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "lvgl.h"
#include "clock.h"
#include "fr_format.h"
#include "settings.h"
#include "wifi.h"

static const char *TAG = "home-dashboard";

// Built-in Montserrat is ASCII only: no accents until the fr-CA fonts are generated.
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

// Wording avoids accents: the built-in fonts can't draw them yet.
static void on_wifi_state(wifi_state_t state, const char *ip)
{
    char text[120];
    uint32_t color = 0xB45309;
    const char *ssid = g_settings.wifi.ssid;
    switch (state) {
    case WIFI_STATE_NOT_CONFIGURED: snprintf(text, sizeof(text), "Wi-Fi: aucun SSID dans settings.json"); break;
    case WIFI_STATE_CONNECTING: snprintf(text, sizeof(text), "Wi-Fi: connexion en cours (%s)", ssid); color = 0x1C1F23; break;
    case WIFI_STATE_CONNECTED: snprintf(text, sizeof(text), "Wi-Fi OK: %s, IP %s", ssid, ip); color = 0x0E6E63; break;
    case WIFI_STATE_WRONG_PASSWORD: snprintf(text, sizeof(text), "Wi-Fi: mot de passe invalide (%s)", ssid); break;
    case WIFI_STATE_NO_NETWORK: snprintf(text, sizeof(text), "Wi-Fi: %s introuvable", ssid); break;
    case WIFI_STATE_ERROR: snprintf(text, sizeof(text), "Wi-Fi: erreur du module C6"); break;
    }
    bsp_display_lock(0);
    lv_label_set_text(s_wifi_label, text);
    lv_obj_set_style_text_color(s_wifi_label, lv_color_hex(color), 0);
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

    s_time_label = add_label(scr, "-- h --", &lv_font_montserrat_48, 0x1C1F23, -230);
    s_date_label = add_label(scr, "Heure non synchronisee", &lv_font_montserrat_28, 0x5B6168, -180);
    lv_timer_create(on_clock_tick, 1000, NULL);

    add_label(scr, "home-dashboard", &lv_font_montserrat_48, 0x1C1F23, -80);
    add_label(scr, status_text(status), &lv_font_montserrat_28,
              status == SETTINGS_OK ? 0x0E6E63 : 0xB45309, 0);

    s_wifi_label = add_label(scr, "Wi-Fi", &lv_font_montserrat_28, 0x1C1F23, 60);
    char line[160];
    snprintf(line, sizeof(line), "API: %s", g_settings.api.url[0] ? g_settings.api.url : "(aucune)");
    add_label(scr, line, &lv_font_montserrat_28, 0x1C1F23, 110);

    bsp_display_unlock();

    // After the screen is up, so a slow or silent C6 never leaves it blank.
    if (wifi_start(g_settings.wifi.ssid, g_settings.wifi.password, on_wifi_state)) {
        clock_start();
    }
}
