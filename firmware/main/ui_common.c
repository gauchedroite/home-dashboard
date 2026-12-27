#include "ui_common.h"

#include <time.h>
#include "api.h"
#include "clock.h"
#include "fonts.h"

lv_obj_t *ui_box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    return o;
}

void ui_flex(lv_obj_t *o, lv_flex_flow_t flow, int gap, lv_flex_align_t cross)
{
    lv_obj_set_flex_flow(o, flow);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, cross, cross);
    lv_obj_set_style_pad_column(o, gap, 0);
    lv_obj_set_style_pad_row(o, gap, 0);
}

lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, "");
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}

void ui_show(lv_obj_t *o, bool visible)
{
    if (visible) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *ui_screen(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_GROUND), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_text_font(scr, &font_fr_20, 0);
    ui_flex(scr, LV_FLEX_FLOW_COLUMN, 0, LV_FLEX_ALIGN_START);
    return scr;
}

lv_obj_t *ui_header(lv_obj_t *scr, const char *title, lv_event_cb_t back, lv_obj_t **title_out)
{
    lv_obj_t *h = ui_box(scr);
    lv_obj_set_size(h, LV_PCT(100), 88);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(h, lv_color_hex(C_HEADER), 0);
    lv_obj_set_style_pad_hor(h, 24, 0);
    ui_flex(h, LV_FLEX_FLOW_ROW, 20, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *b = lv_obj_create(h);
    lv_obj_remove_style_all(b);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, LV_SIZE_CONTENT, 60);
    lv_obj_set_style_pad_left(b, 12, 0);
    lv_obj_set_style_pad_right(b, 20, 0);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_HEADER_BTN_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(C_HEADER_BTN_BORDER), 0);
    ui_flex(b, LV_FLEX_FLOW_ROW, 8, LV_FLEX_ALIGN_CENTER);
    lv_label_set_text(ui_label(b, &font_icons_28, 0xFFFFFF), ICON_PREV);
    lv_label_set_text(ui_label(b, &font_fr_20, 0xFFFFFF), "Retour");
    lv_obj_add_event_cb(b, back, LV_EVENT_CLICKED, NULL);

    lv_obj_t *t = ui_label(h, &font_fr_bold_28, 0xFFFFFF);
    lv_label_set_text(t, title);
    if (title_out) *title_out = t;
    return h;
}

void ui_header_large(lv_obj_t *header, lv_obj_t *title)
{
    lv_obj_t *back = lv_obj_get_child(header, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(back, 1), &font_fr_28, 0); // after the icon
    lv_obj_set_style_text_font(title, &font_fr_44, 0);
}

void ui_today(char out[11])
{
    api_today(out);
    if (out[0] || !clock_is_set()) return;
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    strftime(out, 11, "%Y-%m-%d", &t);
}
