#include "ui_history.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "api.h"
#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "fonts.h"
#include "fr_format.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "history.h"
#include "ui_common.h"

#define IDLE_BACK_MS (5 * 60 * 1000) // left open, Historique goes back to Accueil
#define ROW_H 44 // 13 rows (2 heads, 4 AM and 7 PM foods) fit without scrolling
#define MEAL_W 88
#define C_TABLE_HEAD 0xF8F6F1

static const char *const DAY_ABBR[] = {"Dim", "Lun", "Mar", "Mer", "Jeu", "Ven", "Sam"};

static lv_obj_t *s_scr, *s_back, *s_range, *s_next, *s_body;
static char s_today[11]; // when Historique was opened
static char s_to[11];    // last day shown
static uint32_t s_generation;

static lv_style_t st_cell, st_head_cell, st_name, st_yes, st_no;

// ---------------------------------------------------------------- filling

static void message(const char *text)
{
    lv_obj_clean(s_body);
    lv_label_set_text(ui_label(s_body, &font_fr_24, C_MUTED), text);
}

// A table row: the name column, then 7 day columns, 23 % / 11 % each as in the mockup.
static lv_obj_t *table_row(lv_obj_t *table, bool head, bool last)
{
    lv_obj_t *r = ui_box(table);
    lv_obj_set_size(r, LV_PCT(100), ROW_H);
    ui_flex(r, LV_FLEX_FLOW_ROW, 0, LV_FLEX_ALIGN_CENTER);
    if (head) {
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(C_TABLE_HEAD), 0);
    }
    if (!last) {
        lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(r, 1, 0);
        lv_obj_set_style_border_color(r, lv_color_hex(C_DIVIDER), 0);
    }
    return r;
}

static lv_obj_t *cell(lv_obj_t *row, int col)
{
    lv_obj_t *c = ui_box(row);
    lv_obj_add_style(c, &st_cell, 0);
    lv_obj_set_size(c, LV_PCT(col ? 11 : 23), LV_PCT(100));
    if (col) lv_obj_set_style_pad_hor(c, 4, 0); // room for « Aujourd’hui »
    return c;
}

static void add_meal(const history_t *h, const hist_meal_t *m)
{
    lv_obj_t *line = ui_box(s_body);
    lv_obj_set_width(line, LV_PCT(100));
    ui_flex(line, LV_FLEX_FLOW_ROW, 12, LV_FLEX_ALIGN_START);

    // The meal's colour, as tall as its table: a % height doesn't count when the line
    // sizes itself to its content, so the table sets the height.
    lv_obj_t *tag = ui_box(line);
    lv_obj_set_size(tag, MEAL_W, LV_PCT(100));
    lv_obj_set_style_bg_opa(tag, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tag, lv_color_hex(m->color), 0);
    lv_obj_set_style_radius(tag, 12, 0);
    lv_obj_t *name = ui_label(tag, &font_fr_32, 0xFFFFFF);
    lv_label_set_text(name, m->name);
    lv_obj_center(name);

    lv_obj_t *table = ui_box(line);
    lv_obj_set_width(table, 0);
    lv_obj_set_flex_grow(table, 1);
    lv_obj_set_style_bg_opa(table, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(table, lv_color_white(), 0);
    lv_obj_set_style_border_width(table, 2, 0);
    lv_obj_set_style_border_color(table, lv_color_hex(C_CARD_BORDER), 0);
    lv_obj_set_style_radius(table, 12, 0);
    lv_obj_set_style_clip_corner(table, true, 0);
    ui_flex(table, LV_FLEX_FLOW_COLUMN, 0, LV_FLEX_ALIGN_START);

    lv_obj_t *head = table_row(table, true, false);
    lv_obj_t *c = cell(head, 0);
    lv_obj_t *l = lv_label_create(c);
    lv_obj_add_style(l, &st_head_cell, 0);
    lv_label_set_text(l, "Aliment");
    for (int d = 0; d < HIST_DAYS; d++) {
        c = cell(head, d + 1);
        lv_obj_set_style_flex_main_place(c, LV_FLEX_ALIGN_CENTER, 0);
        l = lv_label_create(c);
        lv_obj_add_style(l, &st_head_cell, 0);
        struct tm t;
        if (!strcmp(h->dates[d], s_today)) {
            lv_label_set_text(l, "Aujourd’hui");
            lv_obj_set_style_text_font(l, &font_fr_18, 0); // too wide at 24
        } else if (fr_parse_date(h->dates[d], &t)) {
            lv_label_set_text_fmt(l, "%s %d", DAY_ABBR[t.tm_wday % 7], t.tm_mday);
        }
    }

    if (!m->n_rows) {
        lv_obj_t *r = table_row(table, false, true);
        l = lv_label_create(cell(r, 0));
        lv_obj_add_style(l, &st_name, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(C_MUTED), 0);
        lv_label_set_text(l, "Aucun aliment");
    }
    for (int i = 0; i < m->n_rows; i++) {
        const hist_row_t *row = &m->rows[i];
        lv_obj_t *r = table_row(table, false, i == m->n_rows - 1);
        l = lv_label_create(cell(r, 0));
        lv_obj_add_style(l, &st_name, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS); // one line: st_name's max height
        lv_label_set_text(l, row->name);
        for (int d = 0; d < HIST_DAYS; d++) {
            c = cell(r, d + 1);
            lv_obj_set_style_flex_main_place(c, LV_FLEX_ALIGN_CENTER, 0);
            l = lv_label_create(c);
            lv_obj_add_style(l, row->checked[d] ? &st_yes : &st_no, 0);
            lv_label_set_text(l, row->checked[d] ? LV_SYMBOL_OK : "–");
        }
    }
}

static void fill(const history_t *h, api_status_t status)
{
    lv_obj_clean(s_body);
    if (status == API_NO_DATA) {
        message("Historique indisponible : serveur injoignable.");
        return;
    }
    if (status == API_OFFLINE) {
        lv_obj_t *note = ui_label(s_body, &font_fr_20, C_BANNER_TEXT);
        lv_label_set_text(note, "Hors ligne · dernier historique reçu");
        lv_obj_set_style_bg_opa(note, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(note, lv_color_hex(C_BANNER_BG), 0);
        lv_obj_set_style_radius(note, 8, 0);
        lv_obj_set_style_pad_hor(note, 12, 0);
        lv_obj_set_style_pad_ver(note, 6, 0);
    }
    for (int i = 0; i < h->n_meals; i++) add_meal(h, &h->meals[i]);
}

typedef struct {
    uint32_t generation;
    char to[11];
} job_t;

static void fetch_task(void *arg)
{
    job_t job = *(job_t *)arg;
    free(arg);
    history_t *h = heap_caps_malloc(sizeof(*h), MALLOC_CAP_SPIRAM);
    api_status_t status = h ? api_fetch_history(job.to, h) : API_NO_DATA;
    bsp_display_lock(0);
    if (job.generation == s_generation) fill(h, status);
    bsp_display_unlock();
    free(h);
    vTaskDelete(NULL);
}

// Shows the 7 days ending on to, and fetches them.
static void show_week(const char *to)
{
    strcpy(s_to, to);
    s_generation++;
    char from[11], range[64];
    fr_add_days(to, -(HIST_DAYS - 1), from);
    fr_format_range(range, sizeof(range), from, to);
    lv_label_set_text(s_range, range);
    lv_obj_set_state(s_next, LV_STATE_DISABLED, strcmp(to, s_today) >= 0);
    message("Chargement…");

    job_t *job = malloc(sizeof(*job));
    if (!job) return;
    job->generation = s_generation;
    strcpy(job->to, to);
    if (xTaskCreate(fetch_task, "history", 6144, job, 3, NULL) != pdPASS) free(job);
}

// ---------------------------------------------------------------- events

static void on_prev(lv_event_t *e)
{
    char to[11];
    fr_add_days(s_to, -HIST_DAYS, to);
    show_week(to);
}

static void on_next(lv_event_t *e)
{
    char to[11];
    fr_add_days(s_to, HIST_DAYS, to);
    if (strcmp(to, s_today) > 0) strcpy(to, s_today); // never past today
    show_week(to);
}

static void on_back(lv_event_t *e)
{
    s_generation++; // drop any answer still on its way
    if (s_back) lv_screen_load(s_back);
}

static void on_idle(lv_timer_t *t)
{
    if (lv_screen_active() == s_scr && lv_display_get_inactive_time(NULL) >= IDLE_BACK_MS) on_back(NULL);
}

// ---------------------------------------------------------------- building

static void init_styles(void)
{
    lv_style_init(&st_cell);
    lv_style_set_pad_hor(&st_cell, 12);
    lv_style_set_layout(&st_cell, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st_cell, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_cross_place(&st_cell, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(&st_cell, LV_FLEX_ALIGN_CENTER);

    lv_style_init(&st_head_cell);
    lv_style_set_text_font(&st_head_cell, &font_fr_24);
    lv_style_set_text_color(&st_head_cell, lv_color_hex(C_MUTED));

    lv_style_init(&st_name);
    lv_style_set_text_font(&st_name, &font_fr_28);
    lv_style_set_max_height(&st_name, lv_font_get_line_height(&font_fr_28));
    lv_style_set_text_color(&st_name, lv_color_hex(C_TEXT));
    lv_style_set_width(&st_name, LV_PCT(100));

    // ✓ in a 34 px teal circle; – in grey.
    lv_style_init(&st_yes);
    lv_style_set_text_font(&st_yes, &font_fr_20);
    lv_style_set_text_color(&st_yes, lv_color_white());
    lv_style_set_text_align(&st_yes, LV_TEXT_ALIGN_CENTER);
    lv_style_set_width(&st_yes, 34);
    lv_style_set_height(&st_yes, 34);
    lv_style_set_pad_top(&st_yes, 4);
    lv_style_set_radius(&st_yes, LV_RADIUS_CIRCLE);
    lv_style_set_bg_opa(&st_yes, LV_OPA_COVER);
    lv_style_set_bg_color(&st_yes, lv_color_hex(C_ACCENT));

    lv_style_init(&st_no);
    lv_style_set_text_font(&st_no, &font_fr_28);
    lv_style_set_text_color(&st_no, lv_color_hex(C_CHEVRON));
}

static lv_obj_t *week_button(lv_obj_t *parent, const char *icon, lv_event_cb_t cb)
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
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void build(void)
{
    init_styles();
    lv_obj_t *scr = s_scr = ui_screen();
    lv_obj_t *title;
    lv_obj_t *h = ui_header(scr, "Historique", on_back, &title);
    ui_header_large(h, title);
    lv_obj_t *spacer = ui_box(h);
    lv_obj_set_flex_grow(spacer, 1);
    week_button(h, ICON_PREV, on_prev);
    s_range = ui_label(h, &font_fr_28, 0xFFFFFF);
    lv_obj_set_style_min_width(s_range, 270, 0);
    lv_obj_set_style_text_align(s_range, LV_TEXT_ALIGN_CENTER, 0);
    s_next = week_button(h, ICON_NEXT, on_next);

    s_body = ui_box(scr);
    lv_obj_set_width(s_body, LV_PCT(100));
    lv_obj_set_flex_grow(s_body, 1);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE); // many categories: scroll
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_CLICKABLE); // ui_box() is not: without it, no touch reaches the scroll
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_set_style_pad_hor(s_body, 24, 0);
    lv_obj_set_style_pad_ver(s_body, 16, 0);
    ui_flex(s_body, LV_FLEX_FLOW_COLUMN, 12, LV_FLEX_ALIGN_START);

    lv_timer_create(on_idle, 30 * 1000, NULL);
}

void ui_history_open(void)
{
    if (!s_scr) build();
    ui_today(s_today);
    s_back = lv_screen_active();
    lv_screen_load(s_scr);
    api_refresh_now(); // pending boxes go out now
    if (s_today[0]) show_week(s_today);
    else message("Date inconnue : en attente du serveur ou de l’heure.");
}
