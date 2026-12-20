// Device settings, read once at boot from settings.json on the microSD card.
// Fields, defaults and rules: see firmware/README.md, "Settings (microSD)".
#pragma once

#include <stdbool.h>

typedef enum {
    SETTINGS_THEME_LIGHT,
    SETTINGS_THEME_DARK,
    SETTINGS_THEME_AUTO,
} settings_theme_t;

typedef enum {
    SETTINGS_OK,          // settings.json read
    SETTINGS_FROM_BACKUP, // settings.json missing or invalid, settings.bak read
    SETTINGS_NO_CARD,     // defaults
    SETTINGS_MISSING,     // defaults
    SETTINGS_INVALID,     // defaults
} settings_status_t;

typedef struct {
    int version;
    struct {
        char ssid[33];     // 802.11 limit: 32 bytes
        char password[65]; // WPA2 limit: 64 characters
    } wifi;
    struct {
        char url[128]; // no trailing slash
        int refresh_minutes;
    } api;
    struct {
        int brightness;
        settings_theme_t theme;
        int dim_after_minutes;
        int sleep_after_minutes;
    } display;
    struct {
        int volume;
        bool tap_sound;
    } audio;
    struct {
        bool show_button_bar;
    } input;
    struct {
        char timezone[64]; // POSIX TZ string
        bool clock_24h;
    } time;
} settings_t;

// Fills *out from <dir>/settings.json, or <dir>/settings.bak if that one is missing or
// invalid. Always leaves *out usable: anything that can't be read takes its default.
// card_mounted false: skips the files and returns SETTINGS_NO_CARD.
settings_status_t settings_load(bool card_mounted, const char *dir, settings_t *out);

// Writes s to <dir>/settings.json: settings.tmp first, the old file becomes settings.bak,
// then settings.tmp is renamed. Fields this firmware does not know are kept.
// Returns false when the card can't be written (nothing is lost: settings.json or
// settings.bak is always whole).
bool settings_save(const char *dir, const settings_t *s);

// The values in use. Changed only from the LVGL task (Paramètres), with the display lock.
extern settings_t g_settings;
