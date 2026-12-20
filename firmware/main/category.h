// GET /categories/{id}?date= (api/README.md): what Détails shows about one category.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "dashboard.h"

#define CAT_MAX_SECTIONS 8
#define CAT_MAX_ITEMS 12
#define CAT_TITLE_SIZE 64
#define CAT_ITEM_SIZE 192
#define CAT_TEXT_SIZE 768
#define CAT_CHIP_CHARS 24 // items all this short show as chips (DESIGN.md)

typedef struct {
    char title[CAT_TITLE_SIZE];
    bool is_text; // text, else items
    char text[CAT_TEXT_SIZE];
    int n_items;
    char items[CAT_MAX_ITEMS][CAT_ITEM_SIZE];
} cat_section_t;

typedef struct {
    char id[DASH_ID_SIZE];
    char name[DASH_NAME_SIZE];
    int n_sections;
    cat_section_t sections[CAT_MAX_SECTIONS];
    int n_last7;
    struct {
        char date[11];
        bool checked;
    } last7[7]; // oldest first; the last is the date asked for
} category_t;

// Parses a /categories/{id} response into *out (zeroed first). Text too long is cut on a
// character boundary; sections or items past the limits are dropped. False when json is
// not such a response.
bool category_parse(const char *json, size_t len, category_t *out);

// Whether the section's items should show as chips: all of them CAT_CHIP_CHARS
// characters or fewer (characters, not bytes).
bool category_items_are_chips(const cat_section_t *s);
