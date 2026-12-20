#include "ui_home.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "api.h"
#include "bsp/esp-bsp.h"
#include "clock.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "fonts.h"
#include "fr_format.h"
#include "intake.h"
#include "settings.h"
#include "ui_common.h"
#include "ui_details.h"
#include "ui_history.h"
#include "ui_schedule.h"
#include "ui_settings.h"

#define FORECAST_TILES 1 // the next day only: the clock needs the room
#define IDLE_BACK_TO_TODAY_MS (5 * 60 * 1000) // a past day left on screen goes back to today

typedef struct {
    lv_obj_t *card, *square, *name, *count, *rows_box;
    lv_obj_t *rows[DASH_MAX_CATEGORIES], *row_names[DASH_MAX_CATEGORIES], *checks[DASH_MAX_CATEGORIES];
} meal_ui_t;

static struct {
    lv_obj_t *date, *shift_line, *shift_dot, *shift_text, *past_line;
    lv_obj_t *clock_area, *clock;
    lv_obj_t *weather, *w_icon, *w_temp, *w_text, *w_minmax, *tiles[FORECAST_TILES], *tile_day[FORECAST_TILES], *tile_temp[FORECAST_TILES];
    lv_obj_t *btn_prev, *btn_next;
    lv_obj_t *banner, *banner_text;
    lv_obj_t *waiting;
    meal_ui_t meals[DASH_MAX_MEALS];
} ui;

EXT_RAM_BSS_ATTR static dashboard_t s_shown; // what is on screen; PSRAM; LVGL task (display lock) only
static api_info_t s_info;
static char s_problem[96];  // guarded by the display lock
static char s_refreshed_for[11]; // midnight check: day for which a refresh was asked

// ---------------------------------------------------------------- small helpers

static void fr_temp(int t, char *out, size_t size)
{
    if (t == DASH_NONE) snprintf(out, size, "–");
    else snprintf(out, size, "%d°", t);
}

static const char *weather_glyph(dash_icon_t icon)
{
    switch (icon) {
    case DASH_ICON_CLEAR: return WEATHER_CLEAR;
    case DASH_ICON_PARTLY_CLOUDY: return WEATHER_PARTLY_CLOUDY;
    case DASH_ICON_CLOUDY: return WEATHER_CLOUDY;
    case DASH_ICON_RAIN: return WEATHER_RAIN;
    case DASH_ICON_SNOW: return WEATHER_SNOW;
    case DASH_ICON_SLEET: return WEATHER_SLEET;
    case DASH_ICON_STORM: return WEATHER_STORM;
    case DASH_ICON_FOG: return WEATHER_FOG;
    default: return WEATHER_UNKNOWN;
    }
}

// ---------------------------------------------------------------- events

static void on_details(lv_event_t *e)
{
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    int m = index / DASH_MAX_CATEGORIES, k = index % DASH_MAX_CATEGORIES;
    if (m >= s_shown.n_meals || k >= s_shown.meals[m].n_categories) return;
    ui_details_open(s_shown.date, s_info.is_today, &s_shown.meals[m], &s_shown.meals[m].categories[k]);
}

static void on_schedule(lv_event_t *e)
{
    ui_schedule_open();
}

static void on_history(lv_event_t *e)
{
    ui_history_open();
}

static void on_settings(lv_event_t *e)
{
    ui_settings_open();
}

static void on_prev(lv_event_t *e)
{
    if (!s_shown.date[0]) return;
    char date[11];
    fr_add_days(s_shown.date, -1, date);
    api_show_date(date);
}

static void on_next(lv_event_t *e)
{
    if (!s_shown.date[0] || s_info.is_today) return;
    char date[11];
    fr_add_days(s_shown.date, 1, date);
    api_show_date(date); // the API turns the server's today back into "today"
}

static void update_count(int m)
{
    const dash_meal_t *meal = &s_shown.meals[m];
    int done = 0;
    for (int k = 0; k < meal->n_categories; k++) done += meal->categories[k].checked;
    lv_label_set_text_fmt(ui.meals[m].count, "%d / %d", done, meal->n_categories);
}

static void on_check(lv_event_t *e)
{
    lv_obj_t *box = lv_event_get_target(e);
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    int m = index / DASH_MAX_CATEGORIES, k = index % DASH_MAX_CATEGORIES;
    if (m >= s_shown.n_meals || k >= s_shown.meals[m].n_categories) return;

    bool checked = lv_obj_has_state(box, LV_STATE_CHECKED);
    dash_category_t *cat = &s_shown.meals[m].categories[k];
    cat->checked = checked;
    update_count(m);
    // Queued (and saved on the card) first, so a refresh can't undo it on screen.
    intake_set(s_shown.date, s_shown.meals[m].id, cat->id, checked);
    api_refresh_now();
}

// The time on screen (HH:MM, always 24 h), redrawn when the minute changes.
static void fill_clock(void)
{
    static char shown[8];
    char text[8] = "--:--";
    if (clock_is_set()) {
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        fr_format_clock(text, sizeof(text), &t);
    }
    if (strcmp(text, shown) != 0) {
        strcpy(shown, text);
        lv_label_set_text(ui.clock, text);
    }
}

static void on_clock_timer(lv_timer_t *t)
{
    fill_clock();
}

// Every 30 s: back to today after a while on a past day, and a refresh at midnight.
static void on_timer(lv_timer_t *t)
{
    if (s_shown.date[0] && !s_info.is_today &&
        lv_display_get_inactive_time(NULL) > IDLE_BACK_TO_TODAY_MS) {
        api_show_date(NULL);
        return;
    }
    if (s_info.is_today && clock_is_set()) {
        time_t now = time(NULL);
        struct tm local;
        localtime_r(&now, &local);
        char today[11];
        strftime(today, sizeof(today), "%Y-%m-%d", &local);
        if (strcmp(today, s_shown.date) != 0 && strcmp(today, s_refreshed_for) != 0) {
            strcpy(s_refreshed_for, today); // once per day change, not every 30 s
            api_refresh_now();
        }
    }
}

// ---------------------------------------------------------------- building

static lv_obj_t *nav_button(lv_obj_t *parent, const char *icon, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, 60, 60);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(C_HEADER_BTN_BORDER), 0);
    lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_t *l = ui_label(b, &font_icons_28, 0xFFFFFF);
    lv_label_set_text(l, icon);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void build_header(lv_obj_t *scr)
{
    lv_obj_t *h = ui_box(scr);
    lv_obj_set_size(h, LV_PCT(100), 96);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(h, lv_color_hex(C_HEADER), 0);
    lv_obj_set_style_pad_hor(h, 24, 0);
    ui_flex(h, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_CENTER);

    // One area: date, shift and weather. Opens Horaire.
    lv_obj_t *area = ui_box(h);
    lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(area, on_schedule, LV_EVENT_CLICKED, NULL);
    lv_obj_set_height(area, LV_PCT(100));
    lv_obj_set_flex_grow(area, 1);
    ui_flex(area, LV_FLEX_FLOW_ROW, 24, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *left = ui_box(area);
    ui_flex(left, LV_FLEX_FLOW_COLUMN, 8, LV_FLEX_ALIGN_START);
    ui.date = ui_label(left, &font_fr_bold_28, 0xFFFFFF);

    ui.shift_line = ui_box(left);
    ui_flex(ui.shift_line, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    ui.shift_dot = ui_box(ui.shift_line);
    lv_obj_set_size(ui.shift_dot, 10, 10);
    lv_obj_set_style_radius(ui.shift_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ui.shift_dot, LV_OPA_COVER, 0);
    ui.shift_text = ui_label(ui.shift_line, &font_fr_16, C_HEADER_TEXT2);

    ui.past_line = ui_box(left);
    ui_flex(ui.past_line, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *chip = ui_label(ui.past_line, &font_fr_14, C_TEXT);
    lv_label_set_text(chip, "JOUR PASSÉ");
    lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(chip, lv_color_hex(C_PAST_CHIP), 0);
    lv_obj_set_style_radius(chip, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(chip, 10, 0);
    lv_obj_set_style_pad_ver(chip, 3, 0);
    lv_obj_t *hint = ui_label(ui.past_line, &font_fr_16, C_HEADER_TEXT2);
    lv_label_set_text(hint, "Touchez › pour revenir à aujourd’hui");

    // The time, centred in the space between the date and the weather.
    ui.clock_area = ui_box(area);
    lv_obj_set_height(ui.clock_area, LV_PCT(100));
    lv_obj_set_flex_grow(ui.clock_area, 1);
    ui.clock = ui_label(ui.clock_area, &font_fr_44, 0xFFFFFF);
    lv_label_set_text(ui.clock, "--:--");
    lv_obj_center(ui.clock);

    ui.weather = ui_box(area);
    ui_flex(ui.weather, LV_FLEX_FLOW_ROW, 14, LV_FLEX_ALIGN_CENTER);
    ui.w_icon = ui_label(ui.weather, &font_weather_56, 0xFFFFFF);
    ui.w_temp = ui_label(ui.weather, &font_fr_44, 0xFFFFFF);
    lv_obj_t *wcol = ui_box(ui.weather);
    ui_flex(wcol, LV_FLEX_FLOW_COLUMN, 4, LV_FLEX_ALIGN_START);
    ui.w_text = ui_label(wcol, &font_fr_16, 0xFFFFFF);
    lv_label_set_long_mode(ui.w_text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(ui.w_text, 200, 0);
    ui.w_minmax = ui_label(wcol, &font_fr_16, C_HEADER_TEXT2);
    lv_obj_t *tiles = ui_box(ui.weather);
    ui_flex(tiles, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_margin_left(tiles, 6, 0);
    for (int i = 0; i < FORECAST_TILES; i++) {
        lv_obj_t *t = ui.tiles[i] = ui_box(tiles);
        lv_obj_set_width(t, 56);
        lv_obj_set_style_pad_ver(t, 6, 0);
        lv_obj_set_style_radius(t, 10, 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(t, lv_color_hex(C_HEADER_BTN), 0);
        ui_flex(t, LV_FLEX_FLOW_COLUMN, 4, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui.tile_day[i] = ui_label(t, &font_fr_14, C_HEADER_TEXT2);
        ui.tile_temp[i] = ui_label(t, &font_fr_18, 0xFFFFFF);
    }

    lv_obj_t *divider = ui_box(h);
    lv_obj_set_size(divider, 2, 56);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(divider, lv_color_hex(C_HEADER_BTN_BORDER), 0);

    lv_obj_t *buttons = ui_box(h);
    ui_flex(buttons, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);
    ui.btn_prev = nav_button(buttons, ICON_PREV, on_prev);
    ui.btn_next = nav_button(buttons, ICON_NEXT, on_next);
    nav_button(buttons, ICON_HISTORY, on_history);
    nav_button(buttons, ICON_SETTINGS, on_settings);
}

static void build_banner(lv_obj_t *scr)
{
    lv_obj_t *b = ui.banner = ui_box(scr);
    lv_obj_set_size(b, LV_PCT(100), 44);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_BANNER_BG), 0);
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(C_BANNER_BORDER), 0);
    lv_obj_set_style_pad_hor(b, 24, 0);
    ui_flex(b, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);
    lv_label_set_text(ui_label(b, &font_fr_20, C_BANNER_TEXT), LV_SYMBOL_WARNING);
    lv_label_set_text(ui_label(b, &font_fr_16, C_BANNER_TEXT), "Hors ligne");
    ui.banner_text = ui_label(b, &font_fr_16, C_BANNER_TEXT);
    lv_obj_set_flex_grow(ui.banner_text, 1);
    lv_label_set_long_mode(ui.banner_text, LV_LABEL_LONG_MODE_DOTS);
    ui_show(b, false);
}

// Shared styles for the repeated parts (DESIGN.md: one lv_style per token). Per-object
// styles there would fill LVGL's 64 KB pool: a full pool once left the weather icon cut.
static lv_style_t st_card, st_card_head, st_row, st_name_area, st_row_name, st_chevron;
static lv_style_t st_check, st_check_on, st_tick;

static void flex_style(lv_style_t *s, lv_flex_flow_t flow, int gap, lv_flex_align_t cross)
{
    lv_style_set_layout(s, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(s, flow);
    lv_style_set_flex_main_place(s, LV_FLEX_ALIGN_START);
    lv_style_set_flex_cross_place(s, cross);
    lv_style_set_flex_track_place(s, cross);
    lv_style_set_pad_column(s, gap);
    lv_style_set_pad_row(s, gap);
}

static void init_styles(void)
{
    lv_style_init(&st_card);
    lv_style_set_height(&st_card, LV_PCT(100));
    lv_style_set_flex_grow(&st_card, 1);
    lv_style_set_bg_opa(&st_card, LV_OPA_COVER);
    lv_style_set_bg_color(&st_card, lv_color_white());
    lv_style_set_border_width(&st_card, 2);
    lv_style_set_border_color(&st_card, lv_color_hex(C_CARD_BORDER));
    lv_style_set_radius(&st_card, 16);
    lv_style_set_clip_corner(&st_card, true);
    flex_style(&st_card, LV_FLEX_FLOW_COLUMN, 0, LV_FLEX_ALIGN_START);

    lv_style_init(&st_card_head);
    lv_style_set_width(&st_card_head, LV_PCT(100));
    lv_style_set_height(&st_card_head, 64);
    lv_style_set_pad_hor(&st_card_head, 20);
    lv_style_set_border_side(&st_card_head, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_width(&st_card_head, 2);
    lv_style_set_border_color(&st_card_head, lv_color_hex(C_CARD_BORDER));
    flex_style(&st_card_head, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_CENTER);

    lv_style_init(&st_row);
    lv_style_set_width(&st_row, LV_PCT(100));
    lv_style_set_height(&st_row, 64);
    lv_style_set_pad_left(&st_row, 20);
    lv_style_set_pad_right(&st_row, 16);
    lv_style_set_border_side(&st_row, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_width(&st_row, 1);
    lv_style_set_border_color(&st_row, lv_color_hex(C_DIVIDER));
    flex_style(&st_row, LV_FLEX_FLOW_ROW, 16, LV_FLEX_ALIGN_CENTER);

    lv_style_init(&st_name_area);
    lv_style_set_flex_grow(&st_name_area, 1);
    flex_style(&st_name_area, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);

    // 32 px (the screen's default is 20). The name gets what the row leaves: card 393,
    // minus padding 36, box 40 and gap 16, minus the chevron and its gap: about 280.
    lv_style_init(&st_row_name);
    lv_style_set_text_font(&st_row_name, &font_fr_32);
    lv_style_set_max_width(&st_row_name, 270);

    lv_style_init(&st_chevron);
    lv_style_set_text_color(&st_chevron, lv_color_hex(C_CHEVRON));
    lv_style_set_text_font(&st_chevron, &font_fr_32);

    lv_style_init(&st_check);
    lv_style_set_width(&st_check, 40);
    lv_style_set_height(&st_check, 40);
    lv_style_set_radius(&st_check, 8);
    lv_style_set_bg_opa(&st_check, LV_OPA_COVER);
    lv_style_set_bg_color(&st_check, lv_color_white());
    lv_style_set_border_width(&st_check, 2);
    lv_style_set_border_color(&st_check, lv_color_hex(C_CHECK_BORDER));
    lv_style_set_text_opa(&st_check, LV_OPA_TRANSP); // the tick inherits it: hidden...
    lv_style_init(&st_check_on);
    lv_style_set_bg_color(&st_check_on, lv_color_hex(C_ACCENT));
    lv_style_set_border_color(&st_check_on, lv_color_hex(C_ACCENT));
    lv_style_set_text_opa(&st_check_on, LV_OPA_COVER); // ...until checked

    lv_style_init(&st_tick);
    lv_style_set_text_font(&st_tick, &font_fr_24);
    lv_style_set_text_color(&st_tick, lv_color_white());
    lv_style_set_align(&st_tick, LV_ALIGN_CENTER);
}

static lv_obj_t *styled_box(lv_obj_t *parent, lv_style_t *style)
{
    lv_obj_t *o = ui_box(parent);
    // ui_box() sets a local "size to content", and local styles beat shared ones: drop it
    // so the shared style's width and height apply.
    lv_obj_remove_local_style_prop(o, LV_STYLE_WIDTH, 0);
    lv_obj_remove_local_style_prop(o, LV_STYLE_HEIGHT, 0);
    lv_obj_add_style(o, style, 0);
    return o;
}

static lv_obj_t *build_check(lv_obj_t *parent, int index)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_set_ext_click_area(c, 12); // the whole 64 px row height
    lv_obj_add_style(c, &st_check, 0);
    lv_obj_add_style(c, &st_check_on, LV_STATE_CHECKED);
    lv_obj_t *tick = lv_label_create(c);
    lv_label_set_text(tick, LV_SYMBOL_OK);
    lv_obj_add_style(tick, &st_tick, 0);
    lv_obj_add_event_cb(c, on_check, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)index);
    return c;
}

static void build_meals(lv_obj_t *scr)
{
    init_styles();

    lv_obj_t *body = ui_box(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_pad_hor(body, 24, 0);
    lv_obj_set_style_pad_ver(body, 20, 0);
    ui_flex(body, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_START);

    ui.waiting = ui_label(body, &font_fr_24, C_MUTED);
    lv_label_set_text(ui.waiting, "En attente des données du serveur…");

    for (int m = 0; m < DASH_MAX_MEALS; m++) {
        meal_ui_t *mu = &ui.meals[m];
        lv_obj_t *card = mu->card = styled_box(body, &st_card);

        lv_obj_t *head = styled_box(card, &st_card_head);
        mu->square = ui_box(head);
        lv_obj_set_size(mu->square, 14, 14);
        lv_obj_set_style_radius(mu->square, 4, 0);
        lv_obj_set_style_bg_opa(mu->square, LV_OPA_COVER, 0);
        mu->name = ui_label(head, &font_fr_bold_24, C_TEXT);
        lv_obj_set_flex_grow(mu->name, 1);
        lv_label_set_long_mode(mu->name, LV_LABEL_LONG_MODE_DOTS);
        mu->count = ui_label(head, &font_fr_18, C_MUTED);

        // The rows fill a column of 7, then the next (a 2-column card: Dîner/Souper).
        mu->rows_box = ui_box(card);
        lv_obj_set_size(mu->rows_box, LV_PCT(100), DASH_ROWS_PER_COLUMN * 64);
        ui_flex(mu->rows_box, LV_FLEX_FLOW_COLUMN_WRAP, 0, LV_FLEX_ALIGN_START);

        for (int k = 0; k < DASH_MAX_CATEGORIES; k++) {
            lv_obj_t *row = mu->rows[k] = styled_box(mu->rows_box, &st_row);
            // Name and chevron: open Détails.
            lv_obj_t *name_area = styled_box(row, &st_name_area);
            lv_obj_add_flag(name_area, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_height(name_area, LV_PCT(100)); // the row's full 64 px
            lv_obj_add_event_cb(name_area, on_details, LV_EVENT_CLICKED,
                                (void *)(intptr_t)(m * DASH_MAX_CATEGORIES + k));
            mu->row_names[k] = lv_label_create(name_area);
            lv_obj_add_style(mu->row_names[k], &st_row_name, 0);
            lv_label_set_long_mode(mu->row_names[k], LV_LABEL_LONG_MODE_DOTS);
            lv_obj_t *chevron = lv_label_create(name_area);
            lv_label_set_text(chevron, LV_SYMBOL_RIGHT);
            lv_obj_add_style(chevron, &st_chevron, 0);
            mu->checks[k] = build_check(row, m * DASH_MAX_CATEGORIES + k);
        }
    }
}

void ui_home_create(lv_obj_t *scr)
{
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_GROUND), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_text_font(scr, &font_fr_20, 0); // inherited by every label
    ui_flex(scr, LV_FLEX_FLOW_COLUMN, 0, LV_FLEX_ALIGN_START);

    build_header(scr);
    build_banner(scr);
    build_meals(scr);
    lv_timer_create(on_timer, 30 * 1000, NULL);
    lv_timer_create(on_clock_timer, 1000, NULL); // a minute changes within 1 s
    ui_home_refresh();

    // LVGL's pool is 64 KB of internal RAM; a glyph that can't get a buffer is not drawn.
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    ESP_LOGI("ui_home", "LVGL pool: %u%% used, biggest free block %u bytes", mon.used_pct,
             (unsigned)mon.free_biggest_size);
}

// ---------------------------------------------------------------- filling

static void fill_header(void)
{
    const dashboard_t *d = &s_shown;
    struct tm t;
    char text[96];
    if (d->date[0] && fr_parse_date(d->date, &t)) {
        fr_format_date(text, sizeof(text), &t);
        lv_label_set_text(ui.date, text);
    } else {
        lv_label_set_text(ui.date, "Accueil");
    }

    bool past = d->date[0] && !s_info.is_today;
    ui_show(ui.past_line, past);
    char start[16], end[16];
    fr_format_hour(start, sizeof(start), d->shift.start);
    fr_format_hour(end, sizeof(end), d->shift.end);
    uint32_t dot = 0;
    switch (d->shift.type) {
    case DASH_SHIFT_DAY:
        snprintf(text, sizeof(text), "Quart de jour · %s à %s", start, end);
        dot = 0xFCD34D;
        break;
    case DASH_SHIFT_NIGHT:
        snprintf(text, sizeof(text), "Quart de nuit ce soir · %s à %s", start, end);
        dot = 0xA5B4FC;
        break;
    case DASH_SHIFT_VACATION:
        snprintf(text, sizeof(text), "Vacances");
        dot = 0x6EE7B7;
        break;
    case DASH_SHIFT_OFF:
        snprintf(text, sizeof(text), "Congé");
        dot = 0x9CA3AF;
        break;
    default:
        text[0] = '\0';
        break;
    }
    ui_show(ui.shift_line, !past && text[0]);
    lv_label_set_text(ui.shift_text, text);
    lv_obj_set_style_bg_color(ui.shift_dot, lv_color_hex(dot), 0);

    ui_show(ui.weather, d->has_weather);
    if (d->has_weather) {
        ui_show(ui.w_icon, d->now.has_now);
        ui_show(ui.w_temp, d->now.has_now);
        ui_show(ui.w_text, d->now.has_now && d->now.text[0]);
        if (d->now.has_now) {
            lv_label_set_text(ui.w_icon, weather_glyph(d->now.icon));
            fr_temp(d->now.temp, text, sizeof(text));
            lv_label_set_text(ui.w_temp, text);
            lv_label_set_text(ui.w_text, d->now.text);
        }
        char max[12], min[12];
        fr_temp(d->today_max, max, sizeof(max));
        fr_temp(d->today_min, min, sizeof(min));
        if (d->today_max != DASH_NONE && d->today_min != DASH_NONE) {
            snprintf(text, sizeof(text), "Max %s · Min %s", max, min);
        } else if (d->today_max != DASH_NONE) {
            snprintf(text, sizeof(text), "Max %s", max);
        } else if (d->today_min != DASH_NONE) {
            snprintf(text, sizeof(text), "Min %s", min);
        } else {
            text[0] = '\0';
        }
        lv_label_set_text(ui.w_minmax, text);
        ui_show(ui.w_minmax, text[0]);

        static const char *const DAYS[] = {"DIM", "LUN", "MAR", "MER", "JEU", "VEN", "SAM"};
        for (int i = 0; i < FORECAST_TILES; i++) {
            bool has = i < d->n_forecast && fr_parse_date(d->forecast[i].date, &t);
            ui_show(ui.tiles[i], has);
            if (!has) continue;
            lv_label_set_text(ui.tile_day[i], DAYS[t.tm_wday]);
            int temp = d->forecast[i].max != DASH_NONE ? d->forecast[i].max : d->forecast[i].min;
            fr_temp(temp, text, sizeof(text));
            lv_label_set_text(ui.tile_temp[i], text);
        }
    }

    if (s_info.is_today || !d->date[0]) lv_obj_add_state(ui.btn_next, LV_STATE_DISABLED);
    else lv_obj_remove_state(ui.btn_next, LV_STATE_DISABLED);
    if (d->date[0]) lv_obj_remove_state(ui.btn_prev, LV_STATE_DISABLED);
    else lv_obj_add_state(ui.btn_prev, LV_STATE_DISABLED);
}

static void fill_banner(void)
{
    bool offline = s_info.status != API_ONLINE;
    ui_show(ui.banner, offline);
    if (!offline) return;

    char text[240];
    int n = snprintf(text, sizeof(text), "%s", s_problem[0] ? s_problem : "Serveur injoignable");
    if (s_info.status == API_NO_DATA) {
        n += snprintf(text + n, sizeof(text) - n, " · aucune donnée");
    } else if (s_info.fetched_at > 1600000000) {
        struct tm t;
        localtime_r(&s_info.fetched_at, &t);
        char when[24];
        fr_format_time(when, sizeof(when), &t);
        n += snprintf(text + n, sizeof(text) - n, " · données de %s", when);
    } else {
        n += snprintf(text + n, sizeof(text) - n, " · données enregistrées sur la carte");
    }
    if (intake_pending() > 0) {
        snprintf(text + n, sizeof(text) - n, " · les cases cochées seront envoyées au retour du serveur");
    }
    lv_label_set_text(ui.banner_text, text);
}

static void fill_meals(void)
{
    const dashboard_t *d = &s_shown;
    bool has_data = s_info.status != API_NO_DATA;
    ui_show(ui.waiting, !has_data);
    for (int m = 0; m < DASH_MAX_MEALS; m++) {
        meal_ui_t *mu = &ui.meals[m];
        bool shown = has_data && m < d->n_meals;
        ui_show(mu->card, shown);
        if (!shown) continue;
        const dash_meal_t *meal = &d->meals[m];
        int columns = dash_card_columns(m, d->n_meals);
        lv_obj_set_flex_grow(mu->card, columns);
        for (int k = 0; k < DASH_MAX_CATEGORIES; k++) {
            lv_obj_set_width(mu->rows[k], LV_PCT(100 / columns));
            // A line between the two columns.
            bool left = columns == 2 && k < DASH_ROWS_PER_COLUMN;
            lv_obj_set_style_border_side(mu->rows[k],
                                         left ? LV_BORDER_SIDE_BOTTOM | LV_BORDER_SIDE_RIGHT : LV_BORDER_SIDE_BOTTOM, 0);
        }
        lv_obj_set_style_bg_color(mu->square, lv_color_hex(meal->color), 0);
        lv_label_set_text(mu->name, meal->name);
        update_count(m);
        for (int k = 0; k < DASH_MAX_CATEGORIES; k++) {
            bool row = k < meal->n_categories;
            ui_show(mu->rows[k], row);
            if (!row) continue;
            lv_label_set_text(mu->row_names[k], meal->categories[k].name);
            if (meal->categories[k].checked) lv_obj_add_state(mu->checks[k], LV_STATE_CHECKED);
            else lv_obj_remove_state(mu->checks[k], LV_STATE_CHECKED);
        }
    }
}

void ui_home_refresh(void)
{
    if (!ui.date) return; // the API can report before the screen exists
    bsp_display_lock(0);
    api_get_dashboard(&s_shown, &s_info);
    fill_clock(); // also right after the time zone changes
    fill_header();
    fill_banner();
    fill_meals();
    bsp_display_unlock();
}

void ui_home_set_problem(const char *text)
{
    bsp_display_lock(0);
    snprintf(s_problem, sizeof(s_problem), "%s", text ? text : "");
    if (ui.banner) fill_banner();
    bsp_display_unlock();
}
