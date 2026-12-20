#include "ui_schedule.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "api.h"
#include "bsp/esp-bsp.h"
#include "clock.h"
#include "esp_attr.h"
#include "fonts.h"
#include "fr_format.h"
#include "schedule.h"
#include "ui_common.h"

#define C_PAST_CELL 0xECE9E2
#define IDLE_BACK_MS (5 * 60 * 1000) // left open, Horaire goes back to Accueil

// Chip colours from DESIGN.md, "Shift and school styles".
typedef struct {
    const char *label;
    uint32_t bg, fg;
} chip_style_t;

static const chip_style_t SHIFT_DAY = {"Jour", 0xFEF3C7, 0x92400E};
static const chip_style_t SHIFT_NIGHT = {"Nuit", 0xE0E7FF, 0x3730A3};
static const chip_style_t SHIFT_VACATION = {"Vacances", 0xD1FAE5, 0x065F46};
static const chip_style_t SHIFT_OFF = {"Congé", C_GROUND, C_MUTED};
static const chip_style_t SCHOOL_PED = {"Journée pédagogique", 0xFCE7F3, 0x9D174D};
static const chip_style_t SCHOOL_HOL = {"Congé scolaire", 0xE0F2FE, 0x075985};

typedef struct {
    lv_obj_t *cell, *num, *today, *shift, *shift_name, *shift_hours, *school;
} cell_ui_t;

static lv_obj_t *s_scr, *s_back, *s_title, *s_note, *s_waiting, *s_grid;
static cell_ui_t s_cells[SCHED_DAYS];
static lv_timer_t *s_idle_timer;
EXT_RAM_BSS_ATTR static schedule_t s_shown; // LVGL task (display lock) only

static lv_style_t st_cell, st_cell_past, st_cell_today, st_chip;

// ---------------------------------------------------------------- filling

static void style_chip(lv_obj_t *chip, const chip_style_t *s)
{
    lv_obj_set_style_bg_color(chip, lv_color_hex(s->bg), 0);
    lv_obj_set_style_text_color(chip, lv_color_hex(s->fg), 0);
}

static void fill_shift(cell_ui_t *c, const schedule_day_t *d)
{
    const chip_style_t *s = d->shift == DASH_SHIFT_DAY        ? &SHIFT_DAY
                            : d->shift == DASH_SHIFT_NIGHT    ? &SHIFT_NIGHT
                            : d->shift == DASH_SHIFT_VACATION ? &SHIFT_VACATION
                            : d->shift == DASH_SHIFT_OFF      ? &SHIFT_OFF
                                                              : NULL;
    ui_show(c->shift, s != NULL);
    if (!s) return;
    style_chip(c->shift, s);
    lv_label_set_text(c->shift_name, s->label);
    char hours[32] = "";
    if (d->shift == DASH_SHIFT_DAY || d->shift == DASH_SHIFT_NIGHT) {
        char start[12], end[12];
        fr_format_hour(start, sizeof(start), d->start);
        fr_format_hour(end, sizeof(end), d->end);
        snprintf(hours, sizeof(hours), "%s à %s", start, end);
    } else if (d->shift == DASH_SHIFT_OFF) {
        strcpy(hours, "—"); // the mockup's off day
    }
    lv_label_set_text(c->shift_hours, hours);
    ui_show(c->shift_hours, hours[0]);
}

static void fill_school(cell_ui_t *c, const schedule_day_t *d)
{
    const chip_style_t *s = d->school == SCHOOL_PEDAGOGICAL ? &SCHOOL_PED
                            : d->school == SCHOOL_HOLIDAY   ? &SCHOOL_HOL
                                                            : NULL;
    const char *plain = d->school == SCHOOL_DAY ? "École" : d->school == SCHOOL_WEEKEND ? "Fin de semaine" : "";
    lv_label_set_text(c->school, s ? s->label : plain);
    ui_show(c->school, s || plain[0]);
    // A plain day has no chip: muted text on the cell's own background.
    lv_obj_set_style_bg_opa(c->school, s ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(c->school, lv_color_hex(s ? s->fg : C_MUTED), 0);
    if (s) lv_obj_set_style_bg_color(c->school, lv_color_hex(s->bg), 0);
}

// Today from the server, else from the clock once it is set.
static void get_today(char today[11], const char *server_today)
{
    if (server_today[0]) {
        strcpy(today, server_today);
        return;
    }
    today[0] = '\0';
    if (!clock_is_set()) return;
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    strftime(today, 11, "%Y-%m-%d", &t);
}

static void fill(void)
{
    api_status_t status;
    char server_today[11], today[11];
    api_get_schedule(&s_shown, &status, server_today);
    get_today(today, server_today);

    const schedule_t *s = &s_shown;
    bool has = s->n_days > 0;
    ui_show(s_waiting, !has);
    ui_show(s_grid, has);
    if (has) {
        char range[64];
        fr_format_range(range, sizeof(range), s->days[0].date, s->days[s->n_days - 1].date);
        lv_label_set_text(s_title, range);
    } else {
        lv_label_set_text(s_title, "Horaire");
    }
    bool offline = status == API_OFFLINE;
    lv_label_set_text(s_note, offline ? "Hors ligne · dernier horaire reçu" : "");
    ui_show(s_note, offline);

    for (int i = 0; i < SCHED_DAYS; i++) {
        cell_ui_t *c = &s_cells[i];
        bool shown = i < s->n_days;
        ui_show(c->cell, shown);
        if (!shown) continue;
        const schedule_day_t *d = &s->days[i];
        struct tm t;
        if (fr_parse_date(d->date, &t)) lv_label_set_text_fmt(c->num, "%d", t.tm_mday);
        else lv_label_set_text(c->num, "");
        bool is_today = today[0] && !strcmp(d->date, today);
        bool past = today[0] && strcmp(d->date, today) < 0; // YYYY-MM-DD sorts as text
        lv_obj_set_state(c->cell, LV_STATE_CHECKED, is_today);
        lv_obj_set_state(c->cell, LV_STATE_DISABLED, past);
        lv_obj_set_style_text_color(c->num, lv_color_hex(past ? C_MUTED : C_TEXT), 0);
        ui_show(c->today, is_today);
        fill_shift(c, d);
        fill_school(c, d);
    }
}

void ui_schedule_refresh(void)
{
    if (!s_scr) return; // not opened yet (the display lock may not even exist yet)
    bsp_display_lock(0);
    fill();
    bsp_display_unlock();
}

// ---------------------------------------------------------------- building

static void init_styles(void)
{
    lv_style_init(&st_cell);
    lv_style_set_radius(&st_cell, 14);
    lv_style_set_bg_opa(&st_cell, LV_OPA_COVER);
    lv_style_set_bg_color(&st_cell, lv_color_white());
    lv_style_set_border_width(&st_cell, 2);
    lv_style_set_border_color(&st_cell, lv_color_hex(C_CARD_BORDER));
    lv_style_set_pad_all(&st_cell, 12);
    lv_style_set_pad_row(&st_cell, 10);
    lv_style_set_layout(&st_cell, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st_cell, LV_FLEX_FLOW_COLUMN);

    // States stand for "past" and "today" (a cell is never clicked).
    lv_style_init(&st_cell_past);
    lv_style_set_bg_color(&st_cell_past, lv_color_hex(C_PAST_CELL));
    lv_style_init(&st_cell_today);
    lv_style_set_border_width(&st_cell_today, 3);
    lv_style_set_border_color(&st_cell_today, lv_color_hex(C_ACCENT));

    lv_style_init(&st_chip);
    lv_style_set_width(&st_chip, LV_PCT(100));
    lv_style_set_radius(&st_chip, 8);
    lv_style_set_bg_opa(&st_chip, LV_OPA_COVER);
    lv_style_set_pad_hor(&st_chip, 10);
    lv_style_set_pad_ver(&st_chip, 8);
}

static void on_back(lv_event_t *e)
{
    if (s_back) lv_screen_load(s_back);
}

static void on_idle(lv_timer_t *t)
{
    if (lv_screen_active() == s_scr && lv_display_get_inactive_time(NULL) >= IDLE_BACK_MS) on_back(NULL);
}

static void legend_chip(lv_obj_t *parent, const chip_style_t *s)
{
    lv_obj_t *l = ui_label(parent, &font_fr_14, s->fg);
    lv_label_set_text(l, s->label);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(l, lv_color_hex(s->bg), 0);
    lv_obj_set_style_radius(l, 8, 0);
    lv_obj_set_style_pad_hor(l, 12, 0);
    lv_obj_set_style_pad_ver(l, 6, 0);
}

static void build_cell(lv_obj_t *grid, int i)
{
    cell_ui_t *c = &s_cells[i];
    lv_obj_t *cell = c->cell = lv_obj_create(grid);
    lv_obj_remove_style_all(cell);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(cell, &st_cell, 0);
    lv_obj_add_style(cell, &st_cell_past, LV_STATE_DISABLED);
    lv_obj_add_style(cell, &st_cell_today, LV_STATE_CHECKED);
    lv_obj_set_grid_cell(cell, LV_GRID_ALIGN_STRETCH, i % 7, 1, LV_GRID_ALIGN_STRETCH, i / 7, 1);

    lv_obj_t *top = ui_box(cell);
    lv_obj_set_width(top, LV_PCT(100));
    c->num = ui_label(top, &font_fr_bold_26, C_TEXT);
    c->today = ui_label(top, &font_fr_14, 0xFFFFFF);
    lv_label_set_text(c->today, "Aujourd’hui");
    lv_obj_set_style_bg_opa(c->today, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c->today, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_radius(c->today, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(c->today, 8, 0);
    lv_obj_set_style_pad_ver(c->today, 3, 0);
    lv_obj_align(c->today, LV_ALIGN_RIGHT_MID, 0, 0);

    c->shift = ui_box(cell);
    lv_obj_add_style(c->shift, &st_chip, 0);
    lv_obj_remove_local_style_prop(c->shift, LV_STYLE_WIDTH, 0); // box()'s size to content
    ui_flex(c->shift, LV_FLEX_FLOW_COLUMN, 2, LV_FLEX_ALIGN_START);
    c->shift_name = lv_label_create(c->shift);
    lv_obj_set_style_text_font(c->shift_name, &font_fr_18, 0);
    c->shift_hours = lv_label_create(c->shift);
    lv_obj_set_style_text_font(c->shift_hours, &font_fr_14, 0);

    lv_obj_t *spacer = ui_box(cell); // the school chip sits at the bottom
    lv_obj_set_flex_grow(spacer, 1);

    c->school = lv_label_create(cell);
    lv_obj_add_style(c->school, &st_chip, 0);
    lv_obj_set_style_text_font(c->school, &font_fr_16, 0);
    lv_label_set_long_mode(c->school, LV_LABEL_LONG_MODE_WRAP);
}

static void build(void)
{
    init_styles();
    lv_obj_t *scr = s_scr = ui_screen();
    lv_obj_t *h = ui_header(scr, "Horaire", on_back, &s_title);
    lv_obj_t *legend = ui_box(h);
    lv_obj_set_flex_grow(legend, 1);
    ui_flex(legend, LV_FLEX_FLOW_ROW, 10, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_flex_align(legend, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    legend_chip(legend, &SHIFT_DAY);
    legend_chip(legend, &SHIFT_NIGHT);
    legend_chip(legend, &SHIFT_VACATION);
    legend_chip(legend, &SCHOOL_PED);
    legend_chip(legend, &SCHOOL_HOL);

    lv_obj_t *body = ui_box(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_pad_hor(body, 24, 0);
    lv_obj_set_style_pad_top(body, 16, 0);
    lv_obj_set_style_pad_bottom(body, 20, 0);
    ui_flex(body, LV_FLEX_FLOW_COLUMN, 10, LV_FLEX_ALIGN_START);

    s_waiting = ui_label(body, &font_fr_24, C_MUTED);
    lv_label_set_text(s_waiting, "En attente de l’horaire du serveur…");
    s_note = ui_label(body, &font_fr_16, C_BANNER_TEXT);
    lv_obj_set_style_bg_opa(s_note, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_note, lv_color_hex(C_BANNER_BG), 0);
    lv_obj_set_style_radius(s_note, 8, 0);
    lv_obj_set_style_pad_hor(s_note, 12, 0);
    lv_obj_set_style_pad_ver(s_note, 6, 0);

    static int32_t cols[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1),
                             LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static int32_t head_rows[] = {LV_GRID_CONTENT, LV_GRID_TEMPLATE_LAST};
    static int32_t rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static const char *const NAMES[] = {"LUN", "MAR", "MER", "JEU", "VEN", "SAM", "DIM"};

    s_grid = ui_box(body); // weekday names and the days, sharing the column widths
    lv_obj_set_width(s_grid, LV_PCT(100));
    lv_obj_set_flex_grow(s_grid, 1);
    ui_flex(s_grid, LV_FLEX_FLOW_COLUMN, 10, LV_FLEX_ALIGN_START);

    lv_obj_t *names = ui_box(s_grid);
    lv_obj_set_width(names, LV_PCT(100));
    lv_obj_set_grid_dsc_array(names, cols, head_rows);
    lv_obj_set_style_pad_column(names, 12, 0);
    for (int i = 0; i < 7; i++) {
        lv_obj_t *l = ui_label(names, &font_fr_16, C_MUTED);
        lv_label_set_text(l, NAMES[i]);
        lv_obj_set_grid_cell(l, LV_GRID_ALIGN_CENTER, i, 1, LV_GRID_ALIGN_CENTER, 0, 1);
    }

    lv_obj_t *days = ui_box(s_grid);
    lv_obj_set_width(days, LV_PCT(100));
    lv_obj_set_flex_grow(days, 1);
    lv_obj_set_grid_dsc_array(days, cols, rows);
    lv_obj_set_style_pad_column(days, 12, 0);
    lv_obj_set_style_pad_row(days, 12, 0);
    for (int i = 0; i < SCHED_DAYS; i++) build_cell(days, i);

    s_idle_timer = lv_timer_create(on_idle, 30 * 1000, NULL);
}

void ui_schedule_open(void)
{
    if (!s_scr) build();
    s_back = lv_screen_active();
    fill();
    lv_screen_load(s_scr);
    api_refresh_now(); // a fresh copy if the server is there
}
