// What the screens share: colours from DESIGN.md and small layout helpers.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#define C_GROUND 0xF3F1EC
#define C_CARD_BORDER 0xE2DED5
#define C_DIVIDER 0xEEEBE4
#define C_FIELD_BORDER 0xD6D1C6
#define C_TEXT 0x1C1F23
#define C_MUTED 0x5B616B
#define C_CHEVRON 0x8A9099
#define C_HEADER 0x1C1F23
#define C_HEADER_TEXT2 0xC9CDD3
#define C_HEADER_BTN 0x2A2E34
#define C_HEADER_BTN_BORDER 0x3A3F46
#define C_ACCENT 0x0E6E63
#define C_ERROR 0xB91C1C
#define C_BANNER_BG 0xFEF3C7
#define C_BANNER_TEXT 0x78350F
#define C_BANNER_BORDER 0xF5D58A
#define C_PAST_CHIP 0xF59E0B
#define C_CHECK_BORDER 0xB8B2A6
#define C_SWITCH_OFF 0xC9C4B8

// A bare container: no theme styles, not clickable, not scrollable, sized to content.
lv_obj_t *ui_box(lv_obj_t *parent);

// Flex layout: items start at the beginning, aligned on the cross axis, gap apart.
void ui_flex(lv_obj_t *o, lv_flex_flow_t flow, int gap, lv_flex_align_t cross);

// An empty label in that font and colour.
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color);

void ui_show(lv_obj_t *o, bool visible);

// Today as YYYY-MM-DD: the server's (it decides what "today" is for the data), else the
// clock's once set, else "".
void ui_today(char out[11]);

// A screen like Accueil's: ground colour, fr-CA font, a column. Not loaded.
lv_obj_t *ui_screen(void);

// The 88 px dark header of the inner screens: « Retour » (calls back), then the title
// (28 px bold). More items can be added to the returned row; *title gets the label.
lv_obj_t *ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back, lv_obj_t **title_out);

// Larger text for a header from ui_header(): « Retour » 28 px, the title 44 px.
void ui_header_large(lv_obj_t *header, lv_obj_t *title);
