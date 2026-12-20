// home-dashboard firmware: so far proves the toolchain, the board support package, the
// display, LVGL and the microSD card work together, and loads settings.json.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "lvgl.h"
#include "settings.h"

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

    add_label(scr, "home-dashboard", &lv_font_montserrat_48, 0x1C1F23, -80);
    add_label(scr, status_text(status), &lv_font_montserrat_28,
              status == SETTINGS_OK ? 0x0E6E63 : 0xB45309, 0);

    char line[200];
    snprintf(line, sizeof(line), "Wi-Fi: %s\nAPI: %s",
             g_settings.wifi.ssid[0] ? g_settings.wifi.ssid : "(aucun)",
             g_settings.api.url[0] ? g_settings.api.url : "(aucune)");
    lv_obj_t *details = add_label(scr, line, &lv_font_montserrat_28, 0x1C1F23, 80);
    lv_obj_set_style_text_align(details, LV_TEXT_ALIGN_CENTER, 0);

    bsp_display_unlock();
}
