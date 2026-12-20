#include "ui_details.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "api.h"
#include "bsp/esp-bsp.h"
#include "category.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "fonts.h"
#include "fr_format.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "intake.h"
#include "ui_common.h"

#define IDLE_BACK_MS (5 * 60 * 1000) // left open, Détails goes back to Accueil
#define REFETCH_MS 1500              // after a checkbox change: the server's own last 7 days
#define CARD_W 606                   // two columns: (1280 - 2 × 24 - 20) / 2

static const char *const DAY_ABBR[] = {"DIM", "LUN", "MAR", "MER", "JEU", "VEN", "SAM"};

// What is shown; LVGL task (display lock) only.
static struct {
    char date[11];
    char meal_id[DASH_ID_SIZE];
    char cat_id[DASH_ID_SIZE];
    bool checked;
} s_cur;

static lv_obj_t *s_scr, *s_back, *s_title, *s_meal_chip, *s_check_text, *s_check;
static lv_obj_t *s_sections, *s_strip, *s_tiles[7], *s_tile_day[7], *s_tile_mark[7], *s_count;
static uint32_t s_generation; // bumped on each open: a late answer for another one is dropped
static lv_timer_t *s_refetch;

EXT_RAM_BSS_ATTR static category_t s_fetched; // written by the fetch task, read under the lock

static lv_style_t st_card, st_chip, st_text;

// ---------------------------------------------------------------- filling

static void message(const char *text)
{
    lv_obj_clean(s_sections);
    lv_obj_t *l = ui_label(s_sections, &font_fr_24, C_MUTED);
    lv_label_set_text(l, text);
}

static void add_section(const cat_section_t *sec)
{
    lv_obj_t *card = ui_box(s_sections);
    lv_obj_add_style(card, &st_card, 0);
    lv_obj_remove_local_style_prop(card, LV_STYLE_WIDTH, 0);
    lv_obj_t *t = ui_label(card, &font_fr_bold_32, C_TEXT);
    lv_label_set_text(t, sec->title);

    if (sec->is_text) {
        lv_obj_t *p = lv_label_create(card);
        lv_obj_add_style(p, &st_text, 0);
        lv_label_set_text(p, sec->text);
    } else if (category_items_are_chips(sec)) {
        lv_obj_t *wrap = ui_box(card);
        lv_obj_set_width(wrap, LV_PCT(100));
        ui_flex(wrap, LV_FLEX_FLOW_ROW_WRAP, 10, LV_FLEX_ALIGN_START);
        for (int i = 0; i < sec->n_items; i++) {
            lv_obj_t *c = lv_label_create(wrap);
            lv_obj_add_style(c, &st_chip, 0);
            lv_label_set_text(c, sec->items[i]);
        }
    } else {
        for (int i = 0; i < sec->n_items; i++) {
            lv_obj_t *row = ui_box(card);
            lv_obj_set_width(row, LV_PCT(100));
            ui_flex(row, LV_FLEX_FLOW_ROW, 10, LV_FLEX_ALIGN_START);
            lv_obj_t *dot = lv_label_create(row);
            lv_obj_add_style(dot, &st_text, 0);
            lv_obj_set_width(dot, LV_SIZE_CONTENT);
            lv_label_set_text(dot, "•");
            lv_obj_t *l = lv_label_create(row);
            lv_obj_add_style(l, &st_text, 0);
            lv_obj_set_width(l, 0);
            lv_obj_set_flex_grow(l, 1);
            lv_label_set_text(l, sec->items[i]);
        }
    }
}

static void show_tile(int i, bool checked)
{
    lv_obj_set_style_bg_color(s_tiles[i], lv_color_hex(checked ? C_ACCENT : C_GROUND), 0);
    lv_obj_set_style_text_color(s_tiles[i], lv_color_hex(checked ? 0xFFFFFF : C_MUTED), 0);
    lv_label_set_text(s_tile_mark[i], checked ? LV_SYMBOL_OK : "–");
    lv_obj_set_state(s_tiles[i], LV_STATE_CHECKED, checked);
}

static void update_count(void)
{
    int n = 0;
    for (int i = 0; i < 7; i++) n += lv_obj_has_state(s_tiles[i], LV_STATE_CHECKED);
    lv_label_set_text_fmt(s_count, "%d / 7", n);
}

// From s_fetched, with the display lock held.
static void fill(void)
{
    const category_t *c = &s_fetched;
    lv_obj_clean(s_sections);
    if (!c->n_sections) message("Pas encore de détails pour cet aliment.");
    for (int i = 0; i < c->n_sections; i++) add_section(&c->sections[i]);

    ui_show(s_strip, c->n_last7 == 7);
    for (int i = 0; i < c->n_last7; i++) {
        struct tm t;
        if (fr_parse_date(c->last7[i].date, &t)) {
            lv_label_set_text_fmt(s_tile_day[i], "%s %d", DAY_ABBR[t.tm_wday % 7], t.tm_mday);
        }
        bool checked = c->last7[i].checked;
        // The day on screen: the box wins while a change may still be on its way. A tick
        // is always right; an untick may hide a log at another meal until the refetch.
        if (!strcmp(c->last7[i].date, s_cur.date) && s_cur.checked) checked = true;
        show_tile(i, checked);
    }
    update_count();
}

typedef struct {
    uint32_t generation;
    char cat_id[DASH_ID_SIZE];
    char date[11];
} fetch_job_t;

static void fetch_task(void *arg)
{
    fetch_job_t job = *(fetch_job_t *)arg;
    free(arg);
    // ~25 KB: PSRAM, one per fetch (a refetch and a new open can overlap).
    category_t *got = heap_caps_malloc(sizeof(*got), MALLOC_CAP_SPIRAM);
    bool ok = got && api_fetch_category(job.cat_id, job.date, got);
    bsp_display_lock(0);
    if (job.generation == s_generation) {
        if (ok) {
            s_fetched = *got;
            fill();
        } else if (!s_fetched.id[0]) {
            message("Détails indisponibles : serveur injoignable.");
        }
    }
    bsp_display_unlock();
    free(got);
    vTaskDelete(NULL);
}

static void start_fetch(void)
{
    fetch_job_t *job = malloc(sizeof(*job));
    if (!job) return;
    job->generation = s_generation;
    strcpy(job->cat_id, s_cur.cat_id);
    strcpy(job->date, s_cur.date);
    if (xTaskCreate(fetch_task, "details", 6144, job, 3, NULL) != pdPASS) free(job);
}

// ---------------------------------------------------------------- events

static void on_refetch(lv_timer_t *t)
{
    s_refetch = NULL;
    start_fetch();
}

static void on_check(lv_event_t *e)
{
    s_cur.checked = !s_cur.checked;
    lv_obj_set_state(s_check, LV_STATE_CHECKED, s_cur.checked);
    intake_set(s_cur.date, s_cur.meal_id, s_cur.cat_id, s_cur.checked);
    api_refresh_now(); // sends it, and Accueil follows
    // The day's tile at once when ticked; the server's view shortly after either way.
    for (int i = 0; i < s_fetched.n_last7; i++) {
        if (!strcmp(s_fetched.last7[i].date, s_cur.date) && s_cur.checked) show_tile(i, true);
    }
    update_count();
    if (s_refetch) lv_timer_delete(s_refetch);
    s_refetch = lv_timer_create(on_refetch, REFETCH_MS, NULL);
    lv_timer_set_repeat_count(s_refetch, 1);
}

static void on_back(lv_event_t *e)
{
    if (s_refetch) {
        lv_timer_delete(s_refetch);
        s_refetch = NULL;
    }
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
    lv_style_init(&st_card);
    lv_style_set_width(&st_card, CARD_W);
    lv_style_set_bg_opa(&st_card, LV_OPA_COVER);
    lv_style_set_bg_color(&st_card, lv_color_white());
    lv_style_set_border_width(&st_card, 2);
    lv_style_set_border_color(&st_card, lv_color_hex(C_CARD_BORDER));
    lv_style_set_radius(&st_card, 16);
    lv_style_set_pad_hor(&st_card, 24);
    lv_style_set_pad_ver(&st_card, 20);
    lv_style_set_pad_row(&st_card, 14);
    lv_style_set_layout(&st_card, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st_card, LV_FLEX_FLOW_COLUMN);

    lv_style_init(&st_chip);
    lv_style_set_text_font(&st_chip, &font_fr_32); // the size of Accueil's food names
    lv_style_set_bg_opa(&st_chip, LV_OPA_COVER);
    lv_style_set_bg_color(&st_chip, lv_color_hex(C_GROUND));
    lv_style_set_radius(&st_chip, 12);
    lv_style_set_pad_hor(&st_chip, 18);
    lv_style_set_pad_ver(&st_chip, 10);

    lv_style_init(&st_text); // paragraphs and list items: 32 px like Accueil's food names
    lv_style_set_text_font(&st_text, &font_fr_32);
    lv_style_set_text_line_space(&st_text, 8);
    lv_style_set_width(&st_text, LV_PCT(100));
}

static void build_header(lv_obj_t *scr)
{
    lv_obj_t *h = ui_header(scr, "", on_back, &s_title);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(s_title, 520, 0);

    s_meal_chip = ui_label(h, &font_fr_16, 0xFFFFFF);
    lv_obj_set_style_bg_opa(s_meal_chip, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_meal_chip, 8, 0);
    lv_obj_set_style_pad_hor(s_meal_chip, 12, 0);
    lv_obj_set_style_pad_ver(s_meal_chip, 6, 0);

    lv_obj_t *spacer = ui_box(h);
    lv_obj_set_flex_grow(spacer, 1);

    // « Noté aujourd'hui » and its box: one 60 px target.
    lv_obj_t *b = lv_obj_create(h);
    lv_obj_remove_style_all(b);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, LV_SIZE_CONTENT, 60);
    lv_obj_set_style_pad_left(b, 20, 0);
    lv_obj_set_style_pad_right(b, 12, 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(C_HEADER_BTN_BORDER), 0);
    ui_flex(b, LV_FLEX_FLOW_ROW, 14, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(b, on_check, LV_EVENT_CLICKED, NULL);
    s_check_text = ui_label(b, &font_fr_18, 0xFFFFFF);

    lv_obj_t *c = s_check = ui_box(b); // drawn like Accueil's boxes
    lv_obj_set_size(c, 40, 40);
    lv_obj_set_style_radius(c, 8, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, lv_color_white(), 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(C_CHECK_BORDER), 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(C_ACCENT), LV_STATE_CHECKED);
    lv_obj_set_style_border_color(c, lv_color_hex(C_ACCENT), LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_opa(c, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_t *tick = ui_label(c, &font_fr_24, 0xFFFFFF);
    lv_label_set_text(tick, LV_SYMBOL_OK);
    lv_obj_center(tick);
}

static void build_strip(lv_obj_t *body)
{
    lv_obj_t *s = s_strip = ui_box(body);
    lv_obj_set_size(s, LV_PCT(100), 104);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s, lv_color_white(), 0);
    lv_obj_set_style_border_width(s, 2, 0);
    lv_obj_set_style_border_color(s, lv_color_hex(C_CARD_BORDER), 0);
    lv_obj_set_style_radius(s, 16, 0);
    lv_obj_set_style_pad_hor(s, 24, 0);
    ui_flex(s, LV_FLEX_FLOW_ROW, 24, LV_FLEX_ALIGN_CENTER);
    lv_label_set_text(ui_label(s, &font_fr_bold_24, C_TEXT), "7 derniers jours");

    lv_obj_t *tiles = ui_box(s);
    lv_obj_set_width(tiles, 0);
    lv_obj_set_flex_grow(tiles, 1);
    ui_flex(tiles, LV_FLEX_FLOW_ROW, 10, LV_FLEX_ALIGN_CENTER);
    for (int i = 0; i < 7; i++) {
        lv_obj_t *t = s_tiles[i] = ui_box(tiles);
        lv_obj_set_height(t, 60);
        lv_obj_set_width(t, 0);
        lv_obj_set_flex_grow(t, 1);
        lv_obj_set_style_radius(t, 10, 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        ui_flex(t, LV_FLEX_FLOW_COLUMN, 2, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_flex_align(t, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        s_tile_day[i] = lv_label_create(t);
        lv_obj_set_style_text_font(s_tile_day[i], &font_fr_14, 0);
        s_tile_mark[i] = lv_label_create(t);
        lv_obj_set_style_text_font(s_tile_mark[i], &font_fr_18, 0);
    }
    s_count = ui_label(s, &font_fr_18, C_ACCENT);
}

static void build(void)
{
    init_styles();
    lv_obj_t *scr = s_scr = ui_screen();
    build_header(scr);

    lv_obj_t *body = ui_box(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_pad_hor(body, 24, 0);
    lv_obj_set_style_pad_ver(body, 20, 0);
    ui_flex(body, LV_FLEX_FLOW_COLUMN, 20, LV_FLEX_ALIGN_START);

    s_sections = ui_box(body); // two columns of cards, scrolling if there are many
    lv_obj_set_width(s_sections, LV_PCT(100));
    lv_obj_set_flex_grow(s_sections, 1);
    lv_obj_add_flag(s_sections, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_sections, LV_DIR_VER);
    ui_flex(s_sections, LV_FLEX_FLOW_ROW_WRAP, 20, LV_FLEX_ALIGN_START);

    build_strip(body);
    lv_timer_create(on_idle, 30 * 1000, NULL);
}

void ui_details_open(const char *date, bool is_today, const dash_meal_t *meal,
                     const dash_category_t *category)
{
    if (!s_scr) build();
    s_generation++;
    strcpy(s_cur.date, date);
    strcpy(s_cur.meal_id, meal->id);
    strcpy(s_cur.cat_id, category->id);
    s_cur.checked = category->checked;
    memset(&s_fetched, 0, sizeof(s_fetched));

    lv_label_set_text(s_title, category->name);
    lv_label_set_text(s_meal_chip, meal->name);
    lv_obj_set_style_bg_color(s_meal_chip, lv_color_hex(meal->color), 0);
    if (is_today) {
        lv_label_set_text(s_check_text, "Noté aujourd’hui");
    } else {
        struct tm t;
        char day[48] = "";
        if (fr_parse_date(date, &t)) fr_format_date(day, sizeof(day), &t);
        if (day[0] >= 'A' && day[0] <= 'Z') day[0] += 'a' - 'A'; // « Noté samedi 19 décembre »
        lv_label_set_text_fmt(s_check_text, "Noté %s", day);
    }
    lv_obj_set_state(s_check, LV_STATE_CHECKED, s_cur.checked);
    ui_show(s_strip, false);
    message("Chargement…");

    s_back = lv_screen_active();
    lv_screen_load(s_scr);
    start_fetch();
}
