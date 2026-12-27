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
#define CARD_W 606                   // two columns: (1280 - 2 × 24 - 20) / 2

// What is shown; LVGL task (display lock) only.
static struct {
    char date[11];
    char meal_id[DASH_ID_SIZE];
    char cat_id[DASH_ID_SIZE];
    bool checked;
} s_cur;

static lv_obj_t *s_scr, *s_back, *s_title, *s_meal_chip, *s_check_text, *s_check;
static lv_obj_t *s_sections;
static uint32_t s_generation; // bumped on each open: a late answer for another one is dropped

EXT_RAM_BSS_ATTR static category_t s_fetched; // written by the fetch task, read under the lock

static lv_style_t st_card, st_chip, st_text;

// ---------------------------------------------------------------- filling

static void message(const char *text)
{
    lv_obj_clean(s_sections);
    lv_obj_t *l = ui_label(s_sections, &font_fr_24, C_MUTED);
    lv_label_set_text(l, text);
}

static void add_section(lv_obj_t *column, const cat_section_t *sec)
{
    lv_obj_t *card = ui_box(column);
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

// From s_fetched, with the display lock held.
static void fill(void)
{
    const category_t *c = &s_fetched;
    lv_obj_clean(s_sections);
    if (!c->n_sections) {
        message("Pas encore de détails pour cet aliment.");
        return;
    }
    // Two independent columns: each card goes under the shorter one, so a short card
    // beside a tall one leaves no hole.
    lv_obj_t *cols[2];
    for (int i = 0; i < 2; i++) {
        cols[i] = ui_box(s_sections);
        lv_obj_set_width(cols[i], CARD_W);
        ui_flex(cols[i], LV_FLEX_FLOW_COLUMN, 20, LV_FLEX_ALIGN_START);
    }
    for (int i = 0; i < c->n_sections; i++) {
        lv_obj_update_layout(s_sections); // for the heights
        add_section(cols[lv_obj_get_height(cols[1]) < lv_obj_get_height(cols[0])], &c->sections[i]);
    }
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
    if (xTaskCreate(fetch_task, "details", 8192, job, 3, NULL) != pdPASS) free(job);
}

// ---------------------------------------------------------------- events

static void on_check(lv_event_t *e)
{
    s_cur.checked = !s_cur.checked;
    lv_obj_set_state(s_check, LV_STATE_CHECKED, s_cur.checked);
    intake_set(s_cur.date, s_cur.meal_id, s_cur.cat_id, s_cur.checked);
    api_refresh_now(); // sends it, and Accueil follows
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
    ui_header_large(h, s_title);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(s_title, 520, 0);
    lv_obj_set_style_max_height(s_title, lv_font_get_line_height(&font_fr_44), 0); // one line

    s_meal_chip = ui_label(h, &font_fr_28, 0xFFFFFF);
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
    s_check_text = ui_label(b, &font_fr_28, 0xFFFFFF);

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
    lv_obj_add_flag(s_sections, LV_OBJ_FLAG_CLICKABLE); // ui_box() is not: without it, no touch reaches the scroll
    lv_obj_set_scroll_dir(s_sections, LV_DIR_VER);
    ui_flex(s_sections, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_START);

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
        if (day[0] >= 'A' && day[0] <= 'Z') day[0] += 'a' - 'A'; // « Noté sam. 19 déc. »
        lv_label_set_text_fmt(s_check_text, "Noté %s", day);
    }
    lv_obj_set_state(s_check, LV_STATE_CHECKED, s_cur.checked);
    message("Chargement…");

    s_back = lv_screen_active();
    lv_screen_load(s_scr);
    start_fetch();
}
