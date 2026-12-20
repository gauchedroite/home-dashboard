#include "ui_settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "api.h"
#include "app.h"
#include "bsp/esp-bsp.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "fonts.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "power.h"
#include "settings.h"
#include "ui_common.h"

#define MAX_NETWORKS 16
#define OTHER_NETWORK "Autre réseau…"
#define SAVED_NOTE "Les modifications sont enregistrées automatiquement"
#define UNSAVED_NOTE "Carte microSD : modifications perdues au redémarrage"

static lv_obj_t *s_scr;  // built on first open, kept
static lv_obj_t *s_back; // the screen Retour goes back to

static struct {
    lv_obj_t *note;
    lv_obj_t *network, *scan_btn, *scan_label, *wifi_hint, *password, *wifi_dot, *wifi_status;
    lv_obj_t *url, *test_btn, *test_result, *refresh;
    lv_obj_t *brightness, *brightness_value, *theme[3], *dim, *sleep;
    lv_obj_t *volume, *volume_value;
    lv_obj_t *button_bar, *tap_sound;
    lv_obj_t *timezone, *clock_24h;
    lv_obj_t *about, *restart_label;
} ui;

// Wi-Fi state, kept even before the screen is built (display lock).
static wifi_state_t s_wifi_state = WIFI_STATE_NOT_CONFIGURED;
static char s_ip[16];

// Names in the network list, in order; the last option is OTHER_NETWORK.
static char s_networks[MAX_NETWORKS][WIFI_SSID_SIZE];
static int s_n_networks;
static char s_pending_ssid[WIFI_SSID_SIZE]; // chosen, waiting for its password

static lv_style_t st_card, st_card_title, st_small, st_field, st_btn, st_row_text;

// ---------------------------------------------------------------- choices

// A dropdown over fixed values; a value from settings.json that is not in the list is
// added at the end, so it stays shown and selected.
typedef struct {
    const int *values;
    const char *const *labels;
    int n;
    const char *custom_fmt; // for a value not in the list
    int *target;            // in g_settings
    unsigned change;
} int_choice_t;

static const int REFRESH_VALUES[] = {1, 5, 15, 30, 60};
static const char *const REFRESH_LABELS[] = {"Toutes les minutes", "Toutes les 5 minutes",
                                             "Toutes les 15 minutes", "Toutes les 30 minutes",
                                             "Toutes les heures"};
static const int DIM_VALUES[] = {1, 2, 5, 10, 0};
static const char *const DIM_LABELS[] = {"1 minute", "2 minutes", "5 minutes", "10 minutes", "Jamais"};
static const int SLEEP_VALUES[] = {5, 10, 30, 60, 0};
static const char *const SLEEP_LABELS[] = {"5 minutes", "10 minutes", "30 minutes", "1 heure", "Jamais"};

static int_choice_t s_refresh_choice = {REFRESH_VALUES, REFRESH_LABELS, 5, "Toutes les %d minutes",
                                        &g_settings.api.refresh_minutes, CHANGED_REFRESH};
static int_choice_t s_dim_choice = {DIM_VALUES, DIM_LABELS, 5, "%d minutes",
                                    &g_settings.display.dim_after_minutes, CHANGED_DISPLAY};
static int_choice_t s_sleep_choice = {SLEEP_VALUES, SLEEP_LABELS, 5, "%d minutes",
                                      &g_settings.display.sleep_after_minutes, CHANGED_DISPLAY};

// POSIX TZ strings for Canada; any other string from settings.json is kept as "Autre".
typedef struct {
    const char *label, *tz;
} zone_t;
static const zone_t ZONES[] = {
    {"Heure de l’Est (Gatineau)", "EST5EDT,M3.2.0,M11.1.0"},
    {"Heure de l’Atlantique", "AST4ADT,M3.2.0,M11.1.0"},
    {"Heure de Terre-Neuve", "NST3:30NDT,M3.2.0,M11.1.0"},
    {"Heure du Centre", "CST6CDT,M3.2.0,M11.1.0"},
    {"Heure de la Saskatchewan", "CST6"},
    {"Heure des Rocheuses", "MST7MDT,M3.2.0,M11.1.0"},
    {"Heure du Pacifique", "PST8PDT,M3.2.0,M11.1.0"},
};
#define N_ZONES (int)(sizeof(ZONES) / sizeof(ZONES[0]))

// ---------------------------------------------------------------- saving

static void changed(unsigned what)
{
    bool saved = app_settings_changed(what);
    lv_label_set_text(ui.note, saved ? SAVED_NOTE : UNSAVED_NOTE);
    lv_obj_set_style_text_color(ui.note, lv_color_hex(saved ? C_HEADER_TEXT2 : C_PAST_CHIP), 0);
}

// ---------------------------------------------------------------- text editor

// Full-screen editor with the on-screen keyboard, over everything (top layer).
typedef void (*edit_done_t)(const char *text); // NULL text: cancelled

static lv_obj_t *s_editor, *s_editor_ta;
static edit_done_t s_editor_done;

static void close_editor(bool ok)
{
    if (!s_editor) return;
    edit_done_t done = s_editor_done;
    char text[128];
    snprintf(text, sizeof(text), "%s", lv_textarea_get_text(s_editor_ta));
    lv_obj_delete(s_editor);
    s_editor = s_editor_ta = NULL;
    s_editor_done = NULL;
    if (done) done(ok ? text : NULL);
}

static void on_editor_ok(lv_event_t *e) { close_editor(true); }
static void on_editor_cancel(lv_event_t *e) { close_editor(false); }

static lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, lv_obj_t **label_out)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_add_style(b, &st_btn, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_CARD_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_opa(b, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    if (label_out) *label_out = l;
    return b;
}

static void open_editor(const char *title, const char *text, int max_len, edit_done_t done)
{
    close_editor(false);
    lv_obj_t *ed = s_editor = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ed);
    lv_obj_set_size(ed, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(ed, LV_OBJ_FLAG_CLICKABLE); // nothing behind it reacts
    lv_obj_remove_flag(ed, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(ed, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(ed, lv_color_hex(C_GROUND), 0);
    lv_obj_set_style_text_color(ed, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_text_font(ed, &font_fr_20, 0);

    lv_obj_t *top = ui_box(ed);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_style_pad_all(top, 24, 0);
    ui_flex(top, LV_FLEX_FLOW_COLUMN, 12, LV_FLEX_ALIGN_START);
    lv_label_set_text(ui_label(top, &font_fr_bold_24, C_TEXT), title);

    lv_obj_t *row = ui_box(top);
    lv_obj_set_width(row, LV_PCT(100));
    ui_flex(row, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *ta = s_editor_ta = lv_textarea_create(row);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, max_len);
    lv_textarea_set_text(ta, text);
    lv_obj_set_flex_grow(ta, 1);
    lv_obj_set_height(ta, 60);
    lv_obj_set_style_text_font(ta, &font_fr_24, 0);
    lv_obj_set_style_border_width(ta, 2, 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_radius(ta, 10, 0);
    lv_obj_add_state(ta, LV_STATE_FOCUSED); // shows the cursor
    lv_obj_set_height(button(row, "Annuler", on_editor_cancel, NULL), 60);
    lv_obj_t *ok = button(row, "Valider", on_editor_ok, NULL);
    lv_obj_set_height(ok, 60);
    lv_obj_set_style_bg_color(ok, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_border_color(ok, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_text_color(ok, lv_color_white(), 0);

    lv_obj_t *kb = lv_keyboard_create(ed);
    lv_obj_set_size(kb, LV_PCT(100), 440);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(kb, &font_fr_24, 0);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, on_editor_ok, LV_EVENT_READY, NULL);      // ✓ key
    lv_obj_add_event_cb(kb, on_editor_cancel, LV_EVENT_CANCEL, NULL); // keyboard key
    s_editor_done = done;
}

// ---------------------------------------------------------------- Wi-Fi

static void show_password(void)
{
    // The length is not secret enough to hide, but the characters are.
    static const char DOTS[] = "••••••••••••";
    lv_label_set_text(ui.password, g_settings.wifi.password[0] ? DOTS : "Aucun (réseau ouvert)");
    lv_obj_set_style_text_color(ui.password, lv_color_hex(g_settings.wifi.password[0] ? C_TEXT : C_MUTED), 0);
}

// Rebuilds the network list: the current network first, then those found by a scan.
static void fill_networks(const char (*found)[WIFI_SSID_SIZE], int n_found)
{
    s_n_networks = 0;
    if (g_settings.wifi.ssid[0]) strcpy(s_networks[s_n_networks++], g_settings.wifi.ssid);
    for (int i = 0; i < n_found && s_n_networks < MAX_NETWORKS; i++) {
        if (strcmp(found[i], g_settings.wifi.ssid) != 0) strcpy(s_networks[s_n_networks++], found[i]);
    }
    char options[MAX_NETWORKS * (WIFI_SSID_SIZE + 1) + sizeof(OTHER_NETWORK)] = "";
    if (!s_n_networks) strcat(options, "Aucun réseau\n");
    for (int i = 0; i < s_n_networks; i++) {
        strcat(options, s_networks[i]);
        strcat(options, "\n");
    }
    strcat(options, OTHER_NETWORK);
    lv_dropdown_set_options(ui.network, options);
    lv_dropdown_set_selected(ui.network, 0);
}

static void set_hint(const char *text)
{
    lv_label_set_text(ui.wifi_hint, text ? text : "");
    ui_show(ui.wifi_hint, text != NULL);
}

static void on_password_typed(const char *text)
{
    if (!text) { // cancelled: back to the network in use
        s_pending_ssid[0] = '\0';
        lv_dropdown_set_selected(ui.network, 0);
        return;
    }
    if (s_pending_ssid[0]) {
        strcpy(g_settings.wifi.ssid, s_pending_ssid);
        s_pending_ssid[0] = '\0';
    }
    snprintf(g_settings.wifi.password, sizeof(g_settings.wifi.password), "%s", text);
    show_password();
    fill_networks(NULL, 0);
    set_hint(NULL);
    changed(CHANGED_WIFI);
}

static void ask_password(const char *ssid)
{
    char title[96];
    snprintf(title, sizeof(title), "Mot de passe de « %s »", ssid);
    open_editor(title, "", sizeof(g_settings.wifi.password) - 1, on_password_typed);
}

static void on_ssid_typed(const char *text)
{
    if (!text || !text[0]) {
        lv_dropdown_set_selected(ui.network, 0);
        return;
    }
    snprintf(s_pending_ssid, sizeof(s_pending_ssid), "%s", text);
    ask_password(s_pending_ssid);
}

static void on_network(lv_event_t *e)
{
    uint32_t sel = lv_dropdown_get_selected(ui.network);
    uint32_t other = s_n_networks ? s_n_networks : 1; // "Aucun réseau" takes index 0
    if (sel == other) {
        open_editor("Nom du réseau Wi-Fi", "", WIFI_SSID_SIZE - 1, on_ssid_typed);
    } else if ((int)sel < s_n_networks && strcmp(s_networks[sel], g_settings.wifi.ssid) != 0) {
        strcpy(s_pending_ssid, s_networks[sel]);
        ask_password(s_pending_ssid);
    }
}

static void on_password(lv_event_t *e)
{
    if (!g_settings.wifi.ssid[0]) return; // choose a network first
    s_pending_ssid[0] = '\0';
    open_editor("Mot de passe Wi-Fi", g_settings.wifi.password, sizeof(g_settings.wifi.password) - 1,
                on_password_typed);
}

static void scan_task(void *arg)
{
    static char found[MAX_NETWORKS][WIFI_SSID_SIZE];
    int n = wifi_scan(found, MAX_NETWORKS);
    bsp_display_lock(0);
    lv_obj_remove_state(ui.scan_btn, LV_STATE_DISABLED);
    lv_label_set_text(ui.scan_label, "Rechercher");
    if (n < 0) {
        set_hint("Recherche impossible pour l’instant : réessayez dans un moment.");
    } else {
        fill_networks((const char (*)[WIFI_SSID_SIZE])found, n);
        set_hint(n ? NULL : "Aucun réseau trouvé.");
        if (n) lv_dropdown_open(ui.network);
    }
    bsp_display_unlock();
    vTaskDelete(NULL);
}

static void on_scan(lv_event_t *e)
{
    lv_obj_add_state(ui.scan_btn, LV_STATE_DISABLED);
    lv_label_set_text(ui.scan_label, "Recherche…");
    set_hint(NULL);
    if (xTaskCreate(scan_task, "wifi_scan", 4096, NULL, 3, NULL) != pdPASS) {
        lv_obj_remove_state(ui.scan_btn, LV_STATE_DISABLED);
        lv_label_set_text(ui.scan_label, "Rechercher");
    }
}

static void show_wifi_state(void)
{
    if (!ui.wifi_status) return;
    char text[48];
    uint32_t color = C_MUTED;
    switch (s_wifi_state) {
    case WIFI_STATE_CONNECTED:
        snprintf(text, sizeof(text), "Connecté · %s", s_ip);
        color = C_ACCENT;
        break;
    case WIFI_STATE_CONNECTING: strcpy(text, "Connexion en cours…"); break;
    case WIFI_STATE_WRONG_PASSWORD: strcpy(text, "Mot de passe refusé"); color = C_ERROR; break;
    case WIFI_STATE_NO_NETWORK: strcpy(text, "Réseau introuvable"); color = C_ERROR; break;
    case WIFI_STATE_ERROR: strcpy(text, "Module Wi-Fi en erreur : redémarrez"); color = C_ERROR; break;
    default: strcpy(text, "Aucun réseau choisi"); break;
    }
    lv_label_set_text(ui.wifi_status, text);
    lv_obj_set_style_text_color(ui.wifi_status, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(ui.wifi_dot, lv_color_hex(color), 0);
}

// ---------------------------------------------------------------- server

static void show_url(void)
{
    bool set = g_settings.api.url[0];
    lv_label_set_text(ui.url, set ? g_settings.api.url : "http://adresse:8080");
    lv_obj_set_style_text_color(ui.url, lv_color_hex(set ? C_TEXT : C_MUTED), 0);
}

static void test_task(void *arg)
{
    char url[sizeof(g_settings.api.url)];
    bsp_display_lock(0);
    strcpy(url, g_settings.api.url);
    bsp_display_unlock();

    int ms = 0;
    int status = url[0] ? api_test(url, &ms) : 0;

    char text[64];
    uint32_t color = C_ERROR;
    if (!url[0]) strcpy(text, "Aucune adresse");
    else if (status == 200) {
        snprintf(text, sizeof(text), "OK · %d ms", ms);
        color = C_ACCENT;
    } else if (status < 0) strcpy(text, "Serveur injoignable");
    else snprintf(text, sizeof(text), "Erreur HTTP %d", status);

    bsp_display_lock(0);
    lv_label_set_text(ui.test_result, text);
    lv_obj_set_style_text_color(ui.test_result, lv_color_hex(color), 0);
    lv_obj_remove_state(ui.test_btn, LV_STATE_DISABLED);
    bsp_display_unlock();
    vTaskDelete(NULL);
}

static void run_test(void)
{
    lv_obj_add_state(ui.test_btn, LV_STATE_DISABLED);
    lv_label_set_text(ui.test_result, "Test en cours…");
    lv_obj_set_style_text_color(ui.test_result, lv_color_hex(C_MUTED), 0);
    if (xTaskCreate(test_task, "api_test", 6144, NULL, 3, NULL) != pdPASS) {
        lv_obj_remove_state(ui.test_btn, LV_STATE_DISABLED);
    }
}

static void on_test(lv_event_t *e) { run_test(); }

static void on_url_typed(const char *text)
{
    if (!text) return;
    char url[sizeof(g_settings.api.url)];
    while (*text == ' ') text++;
    // "192.168.1.10:8080" is what people type: assume http.
    bool scheme = !strncmp(text, "http://", 7) || !strncmp(text, "https://", 8);
    snprintf(url, sizeof(url), "%s%s", scheme || !text[0] ? "" : "http://", text);
    size_t n = strlen(url);
    while (n > 0 && (url[n - 1] == '/' || url[n - 1] == ' ')) url[--n] = '\0';
    strcpy(g_settings.api.url, url);
    show_url();
    changed(CHANGED_SERVER);
    if (url[0]) run_test();
}

static void on_url(lv_event_t *e)
{
    open_editor("URL du serveur", g_settings.api.url, sizeof(g_settings.api.url) - 1, on_url_typed);
}

// ---------------------------------------------------------------- display, audio, inputs, time

static void on_int_choice(lv_event_t *e)
{
    int_choice_t *c = lv_event_get_user_data(e);
    uint32_t sel = lv_dropdown_get_selected(lv_event_get_target_obj(e));
    if ((int)sel >= c->n) return; // the custom value: unchanged
    *c->target = c->values[sel];
    changed(c->change);
}

static void set_int_choice(lv_obj_t *dd, const int_choice_t *c)
{
    char options[256] = "";
    int sel = -1;
    for (int i = 0; i < c->n; i++) {
        if (i) strcat(options, "\n");
        strcat(options, c->labels[i]);
        if (c->values[i] == *c->target) sel = i;
    }
    if (sel < 0) {
        char custom[48];
        snprintf(custom, sizeof(custom), c->custom_fmt, *c->target);
        strcat(options, "\n");
        strcat(options, custom);
        sel = c->n;
    }
    lv_dropdown_set_options(dd, options);
    lv_dropdown_set_selected(dd, sel);
}

static void set_zone_choice(lv_obj_t *dd)
{
    char options[512] = "";
    int sel = -1;
    for (int i = 0; i < N_ZONES; i++) {
        if (i) strcat(options, "\n");
        strcat(options, ZONES[i].label);
        if (!strcmp(ZONES[i].tz, g_settings.time.timezone)) sel = i;
    }
    if (sel < 0) {
        strcat(options, "\nAutre : ");
        strncat(options, g_settings.time.timezone, sizeof(options) - strlen(options) - 1);
        sel = N_ZONES;
    }
    lv_dropdown_set_options(dd, options);
    lv_dropdown_set_selected(dd, sel);
}

static void on_zone(lv_event_t *e)
{
    uint32_t sel = lv_dropdown_get_selected(ui.timezone);
    if ((int)sel >= N_ZONES) return;
    strcpy(g_settings.time.timezone, ZONES[sel].tz);
    changed(CHANGED_TIME);
}

static void show_percent(lv_obj_t *label, int value)
{
    lv_label_set_text_fmt(label, "%d %%", value);
}

static void on_brightness(lv_event_t *e)
{
    g_settings.display.brightness = lv_slider_get_value(ui.brightness);
    show_percent(ui.brightness_value, g_settings.display.brightness);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) changed(CHANGED_DISPLAY); // saved once, on release
    else power_apply();                                                       // live while dragging
}

static void on_volume(lv_event_t *e)
{
    g_settings.audio.volume = lv_slider_get_value(ui.volume);
    show_percent(ui.volume_value, g_settings.audio.volume);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) changed(CHANGED_OTHER);
}

static void show_theme(void)
{
    for (int i = 0; i < 3; i++) {
        if (i == (int)g_settings.display.theme) lv_obj_add_state(ui.theme[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(ui.theme[i], LV_STATE_CHECKED);
    }
}

static void on_theme(lv_event_t *e)
{
    g_settings.display.theme = (settings_theme_t)(intptr_t)lv_event_get_user_data(e);
    show_theme();
    changed(CHANGED_OTHER);
}

static void on_switch(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target_obj(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (sw == ui.button_bar) g_settings.input.show_button_bar = on;
    else if (sw == ui.tap_sound) g_settings.audio.tap_sound = on;
    else if (sw == ui.clock_24h) g_settings.time.clock_24h = on;
    changed(sw == ui.clock_24h ? CHANGED_TIME : CHANGED_OTHER);
}

// ---------------------------------------------------------------- about, restart

static bool s_restart_armed;

static void on_disarm(lv_timer_t *t)
{
    s_restart_armed = false;
    lv_label_set_text(ui.restart_label, "Redémarrer");
}

static void on_restart(lv_event_t *e)
{
    if (s_restart_armed) esp_restart();
    // A second tap within 4 s: a brush against the screen does not restart it.
    s_restart_armed = true;
    lv_label_set_text(ui.restart_label, "Toucher encore");
    lv_timer_set_repeat_count(lv_timer_create(on_disarm, 4000, NULL), 1);
}

static void show_about(void)
{
    char text[96];
    snprintf(text, sizeof(text), "Micrologiciel %s\nAdresse IP %s", esp_app_get_description()->version,
             s_wifi_state == WIFI_STATE_CONNECTED ? s_ip : "–");
    lv_label_set_text(ui.about, text);
}

// ---------------------------------------------------------------- building

static void init_styles(void)
{
    lv_style_init(&st_card);
    lv_style_set_width(&st_card, LV_PCT(100));
    lv_style_set_bg_opa(&st_card, LV_OPA_COVER);
    lv_style_set_bg_color(&st_card, lv_color_white());
    lv_style_set_border_width(&st_card, 2);
    lv_style_set_border_color(&st_card, lv_color_hex(C_CARD_BORDER));
    lv_style_set_radius(&st_card, 16);
    lv_style_set_pad_hor(&st_card, 20);
    lv_style_set_pad_ver(&st_card, 16);
    lv_style_set_pad_row(&st_card, 12);
    lv_style_set_pad_column(&st_card, 12);
    lv_style_set_layout(&st_card, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st_card, LV_FLEX_FLOW_COLUMN);

    lv_style_init(&st_card_title);
    lv_style_set_text_font(&st_card_title, &font_fr_bold_24);

    lv_style_init(&st_small); // field labels: 14 px, muted
    lv_style_set_text_font(&st_small, &font_fr_14);
    lv_style_set_text_color(&st_small, lv_color_hex(C_MUTED));

    lv_style_init(&st_field);
    lv_style_set_height(&st_field, 48);
    lv_style_set_bg_opa(&st_field, LV_OPA_COVER);
    lv_style_set_bg_color(&st_field, lv_color_white());
    lv_style_set_border_width(&st_field, 2);
    lv_style_set_border_color(&st_field, lv_color_hex(C_FIELD_BORDER));
    lv_style_set_radius(&st_field, 10);
    lv_style_set_pad_hor(&st_field, 12);
    lv_style_set_pad_ver(&st_field, 12);
    lv_style_set_text_font(&st_field, &font_fr_18);
    lv_style_set_text_color(&st_field, lv_color_hex(C_TEXT));

    lv_style_init(&st_btn);
    lv_style_set_height(&st_btn, 48);
    lv_style_set_width(&st_btn, LV_SIZE_CONTENT);
    lv_style_set_bg_opa(&st_btn, LV_OPA_COVER);
    lv_style_set_bg_color(&st_btn, lv_color_hex(C_GROUND));
    lv_style_set_border_width(&st_btn, 2);
    lv_style_set_border_color(&st_btn, lv_color_hex(C_FIELD_BORDER));
    lv_style_set_radius(&st_btn, 10);
    lv_style_set_pad_hor(&st_btn, 16);
    lv_style_set_text_font(&st_btn, &font_fr_18);
    lv_style_set_text_color(&st_btn, lv_color_hex(C_TEXT));

    lv_style_init(&st_row_text); // switch rows: 17 px semibold in the mockup
    lv_style_set_text_font(&st_row_text, &font_fr_18);
    lv_style_set_text_color(&st_row_text, lv_color_hex(C_TEXT));
}

static lv_obj_t *card(lv_obj_t *col, const char *title)
{
    lv_obj_t *c = ui_box(col);
    lv_obj_add_style(c, &st_card, 0);
    lv_obj_remove_local_style_prop(c, LV_STYLE_WIDTH, 0); // box()'s size to content
    if (title) {
        lv_obj_t *t = lv_label_create(c);
        lv_obj_add_style(t, &st_card_title, 0);
        lv_label_set_text(t, title);
    }
    return c;
}

// A labelled block: small label above, the control below (6 px apart).
static lv_obj_t *group(lv_obj_t *card, const char *text, lv_obj_t **value_label)
{
    lv_obj_t *g = ui_box(card);
    lv_obj_set_width(g, LV_PCT(100));
    ui_flex(g, LV_FLEX_FLOW_COLUMN, 6, LV_FLEX_ALIGN_START);
    lv_obj_t *head = ui_box(g);
    lv_obj_set_width(head, LV_PCT(100));
    lv_obj_t *l = lv_label_create(head);
    lv_obj_add_style(l, &st_small, 0);
    lv_label_set_text(l, text);
    if (value_label) { // e.g. "70 %" on the right
        *value_label = lv_label_create(head);
        lv_obj_add_style(*value_label, &st_small, 0);
        lv_obj_align(*value_label, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return g;
}

// A tappable field showing a value; opens the editor.
static lv_obj_t *field(lv_obj_t *parent, lv_event_cb_t cb)
{
    lv_obj_t *f = lv_obj_create(parent);
    lv_obj_remove_style_all(f);
    lv_obj_add_style(f, &st_field, 0);
    lv_obj_set_style_border_color(f, lv_color_hex(C_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_width(f, LV_PCT(100));
    lv_obj_remove_flag(f, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(f, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(f);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    return l; // the label is what gets updated
}

static lv_obj_t *dropdown(lv_obj_t *parent, lv_event_cb_t cb, void *user)
{
    lv_obj_t *dd = lv_dropdown_create(parent);
    lv_obj_add_style(dd, &st_field, 0);
    lv_obj_set_width(dd, LV_PCT(100));
    lv_obj_set_style_pad_ver(dd, 13, 0);
    lv_obj_t *list = lv_dropdown_get_list(dd);
    lv_obj_set_style_text_font(list, &font_fr_20, 0);
    lv_obj_set_style_max_height(list, 360, 0);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, user);
    return dd;
}

static lv_obj_t *slider(lv_obj_t *parent, int min, int max, lv_event_cb_t cb)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_slider_set_range(s, min, max);
    lv_obj_set_size(s, LV_PCT(100), 12);
    lv_obj_set_style_pad_all(s, 10, LV_PART_KNOB); // a 32 px knob
    lv_obj_set_style_margin_ver(s, 12, 0);
    lv_obj_set_ext_click_area(s, 16);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
    return s;
}

// A row with a 17 px name on the left and a control (or status text) on the right.
static lv_obj_t *switch_row(lv_obj_t *card, const char *text, bool with_switch)
{
    lv_obj_t *row = ui_box(card);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_style_min_height(row, 48, 0);
    ui_flex(row, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *l = lv_label_create(row);
    lv_obj_add_style(l, &st_row_text, 0);
    lv_label_set_text(l, text);
    lv_obj_set_flex_grow(l, 1);
    if (!with_switch) return row;
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 64, 36);
    lv_obj_set_style_bg_color(sw, lv_color_hex(C_SWITCH_OFF), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_add_event_cb(sw, on_switch, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

static void on_back(lv_event_t *e)
{
    close_editor(false);
    if (s_back) lv_screen_load(s_back);
}

static void build_header(lv_obj_t *scr)
{
    lv_obj_t *h = ui_box(scr);
    lv_obj_set_size(h, LV_PCT(100), 88);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(h, lv_color_hex(C_HEADER), 0);
    lv_obj_set_style_pad_hor(h, 24, 0);
    ui_flex(h, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *back = lv_obj_create(h);
    lv_obj_remove_style_all(back);
    lv_obj_remove_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(back, LV_SIZE_CONTENT, 60);
    lv_obj_set_style_pad_left(back, 12, 0);
    lv_obj_set_style_pad_right(back, 20, 0);
    lv_obj_set_style_radius(back, 12, 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(C_HEADER_BTN), 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(C_HEADER_BTN_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(back, 2, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(C_HEADER_BTN_BORDER), 0);
    ui_flex(back, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    lv_label_set_text(ui_label(back, &font_icons_28, 0xFFFFFF), ICON_PREV);
    lv_label_set_text(ui_label(back, &font_fr_20, 0xFFFFFF), "Retour");
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    lv_label_set_text(ui_label(h, &font_fr_bold_28, 0xFFFFFF), "Paramètres");
    ui.note = ui_label(h, &font_fr_16, C_HEADER_TEXT2);
    lv_obj_set_flex_grow(ui.note, 1);
    lv_obj_set_style_text_align(ui.note, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(ui.note, SAVED_NOTE);
}

static void build_wifi(lv_obj_t *col)
{
    lv_obj_t *c = card(col, "Wi-Fi");
    lv_obj_t *g = group(c, "Réseau", NULL);
    lv_obj_t *row = ui_box(g);
    lv_obj_set_width(row, LV_PCT(100));
    ui_flex(row, LV_FLEX_FLOW_ROW, 10, LV_FLEX_ALIGN_CENTER);
    ui.network = dropdown(row, on_network, NULL);
    lv_obj_set_width(ui.network, 0);
    lv_obj_set_flex_grow(ui.network, 1);
    ui.scan_btn = button(row, "Rechercher", on_scan, &ui.scan_label);
    ui.wifi_hint = ui_label(g, &font_fr_14, C_MUTED);
    ui_show(ui.wifi_hint, false);

    g = group(c, "Mot de passe", NULL);
    ui.password = field(g, on_password);

    lv_obj_t *st = ui_box(c);
    ui_flex(st, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    ui.wifi_dot = ui_box(st);
    lv_obj_set_size(ui.wifi_dot, 10, 10);
    lv_obj_set_style_radius(ui.wifi_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ui.wifi_dot, LV_OPA_COVER, 0);
    ui.wifi_status = ui_label(st, &font_fr_16, C_MUTED);
}

static void build_server(lv_obj_t *col)
{
    lv_obj_t *c = card(col, "Serveur API");
    lv_obj_t *g = group(c, "URL du serveur", NULL);
    ui.url = field(g, on_url);

    lv_obj_t *row = ui_box(c);
    ui_flex(row, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);
    ui.test_btn = button(row, "Tester la connexion", on_test, NULL);
    ui.test_result = ui_label(row, &font_fr_16, C_MUTED);

    g = group(c, "Fréquence d’actualisation", NULL);
    ui.refresh = dropdown(g, on_int_choice, &s_refresh_choice);
}

static void build_display(lv_obj_t *col)
{
    lv_obj_t *c = card(col, "Affichage");
    lv_obj_t *g = group(c, "Luminosité", &ui.brightness_value);
    ui.brightness = slider(g, 10, 100, on_brightness);

    g = group(c, "Thème", NULL);
    lv_obj_t *seg = ui_box(g);
    lv_obj_set_width(seg, LV_PCT(100));
    lv_obj_set_style_border_width(seg, 2, 0);
    lv_obj_set_style_border_color(seg, lv_color_hex(C_FIELD_BORDER), 0);
    lv_obj_set_style_radius(seg, 10, 0);
    lv_obj_set_style_clip_corner(seg, true, 0);
    ui_flex(seg, LV_FLEX_FLOW_ROW, 0, LV_FLEX_ALIGN_CENTER);
    static const char *const names[] = {"Clair", "Sombre", "Auto"};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = ui.theme[i] = lv_obj_create(seg);
        lv_obj_remove_style_all(b);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_height(b, 44);
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_white(), 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(C_TEXT), LV_STATE_CHECKED);
        lv_obj_set_style_text_color(b, lv_color_hex(C_TEXT), 0);
        lv_obj_set_style_text_color(b, lv_color_white(), LV_STATE_CHECKED);
        lv_obj_set_style_text_font(b, &font_fr_16, 0);
        if (i) {
            lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_width(b, 2, 0);
            lv_obj_set_style_border_color(b, lv_color_hex(C_FIELD_BORDER), 0);
        }
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, names[i]);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, on_theme, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    g = group(c, "Atténuer l’écran après", NULL);
    ui.dim = dropdown(g, on_int_choice, &s_dim_choice);
    g = group(c, "Éteindre l’écran après", NULL);
    ui.sleep = dropdown(g, on_int_choice, &s_sleep_choice);

    c = card(col, "Audio");
    g = group(c, "Volume · haut-parleur intégré", &ui.volume_value);
    ui.volume = slider(g, 0, 100, on_volume);
}

static void build_inputs_time(lv_obj_t *col)
{
    lv_obj_t *c = card(col, "Entrées");
    ui.button_bar = switch_row(c, "Barre de boutons 1 à 6", true);
    lv_obj_t *kb = switch_row(c, "Clavier 6 touches", false);
    lv_label_set_text(ui_label(kb, &font_fr_16, C_MUTED), "Non connecté");
    ui.tap_sound = switch_row(c, "Son au toucher", true);

    c = card(col, "Date et heure");
    lv_obj_t *g = group(c, "Fuseau horaire", NULL);
    ui.timezone = dropdown(g, on_zone, NULL);
    ui.clock_24h = switch_row(c, "Format 24 heures", true);

    c = card(col, NULL);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui.about = ui_label(c, &font_fr_16, C_MUTED);
    lv_obj_set_flex_grow(ui.about, 1);
    lv_obj_set_style_text_line_space(ui.about, 4, 0);
    button(c, "Redémarrer", on_restart, &ui.restart_label);
}

static void build(void)
{
    // The default theme styles the widgets used here (dropdown, slider, switch,
    // keyboard): give it the accent colour and the fr-CA font.
    lv_display_t *disp = lv_display_get_default();
    lv_display_set_theme(disp, lv_theme_default_init(disp, lv_color_hex(C_ACCENT),
                                                     lv_color_hex(C_MUTED), false, &font_fr_20));
    init_styles();

    lv_obj_t *scr = s_scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_GROUND), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_text_font(scr, &font_fr_20, 0);
    ui_flex(scr, LV_FLEX_FLOW_COLUMN, 0, LV_FLEX_ALIGN_START);
    build_header(scr);

    lv_obj_t *body = ui_box(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE); // only if a column ever overflows
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_style_pad_hor(body, 24, 0);
    lv_obj_set_style_pad_ver(body, 12, 0);
    ui_flex(body, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_START);

    lv_obj_t *cols[3];
    for (int i = 0; i < 3; i++) {
        cols[i] = ui_box(body);
        lv_obj_set_width(cols[i], 0);
        lv_obj_set_flex_grow(cols[i], 1); // 3 equal columns
        ui_flex(cols[i], LV_FLEX_FLOW_COLUMN, 20, LV_FLEX_ALIGN_START);
    }
    build_wifi(cols[0]);
    build_server(cols[0]);
    build_display(cols[1]);
    build_inputs_time(cols[2]);
}

// Puts every control back in step with g_settings.
static void load_values(void)
{
    fill_networks(NULL, 0);
    set_hint(NULL);
    show_password();
    show_wifi_state();
    show_url();
    lv_label_set_text(ui.test_result, "");
    set_int_choice(ui.refresh, &s_refresh_choice);
    lv_slider_set_value(ui.brightness, g_settings.display.brightness, LV_ANIM_OFF);
    show_percent(ui.brightness_value, g_settings.display.brightness);
    show_theme();
    set_int_choice(ui.dim, &s_dim_choice);
    set_int_choice(ui.sleep, &s_sleep_choice);
    lv_slider_set_value(ui.volume, g_settings.audio.volume, LV_ANIM_OFF);
    show_percent(ui.volume_value, g_settings.audio.volume);
    lv_obj_set_state(ui.button_bar, LV_STATE_CHECKED, g_settings.input.show_button_bar);
    lv_obj_set_state(ui.tap_sound, LV_STATE_CHECKED, g_settings.audio.tap_sound);
    set_zone_choice(ui.timezone);
    lv_obj_set_state(ui.clock_24h, LV_STATE_CHECKED, g_settings.time.clock_24h);
    show_about();
}

void ui_settings_open(void)
{
    if (!s_scr) build();
    s_back = lv_screen_active();
    load_values();
    lv_screen_load(s_scr);
}

void ui_settings_set_wifi(wifi_state_t state, const char *ip)
{
    bsp_display_lock(0);
    s_wifi_state = state;
    snprintf(s_ip, sizeof(s_ip), "%s", ip ? ip : "");
    if (s_scr) {
        show_wifi_state();
        show_about();
    }
    bsp_display_unlock();
}
