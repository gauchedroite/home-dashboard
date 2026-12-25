#include "power.h"

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "lvgl.h"
#include "settings.h"

static const char *TAG = "power";

#define DIM_PERCENT 5 // or the brightness itself, if that is lower
#define CHECK_MS 500

typedef power_level_t level_t;

static volatile level_t s_level = LEVEL_ON;
static lv_obj_t *s_catcher; // while off: swallows the waking touch

static void set_level(level_t level)
{
    int bright = g_settings.display.brightness;
    // No redraws while off. Only redraws: the panel's display-off command would also
    // stop the ST7123's touch, which shares the chip, and nothing could wake the screen.
    lv_display_t *disp = lv_display_get_default();
    lv_timer_t *refr = lv_display_get_refr_timer(disp);
    if (level != LEVEL_OFF && s_level == LEVEL_OFF) {
        lv_obj_invalidate(lv_display_get_screen_active(disp));
        lv_timer_resume(refr);
        lv_refr_now(disp); // the current picture is in place before the backlight returns
    }
    switch (level) {
    case LEVEL_ON: bsp_display_brightness_set(bright); break;
    case LEVEL_DIM: bsp_display_brightness_set(bright < DIM_PERCENT ? bright : DIM_PERCENT); break;
    case LEVEL_OFF: bsp_display_brightness_set(0); break;
    }
    if (level == LEVEL_OFF && s_level != LEVEL_OFF) lv_timer_pause(refr);
    if (level == LEVEL_OFF && !s_catcher) {
        // On the top layer, over every screen: the first touch lands here, not on a
        // checkbox nobody could see.
        s_catcher = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(s_catcher);
        lv_obj_set_size(s_catcher, LV_PCT(100), LV_PCT(100));
        lv_obj_add_flag(s_catcher, LV_OBJ_FLAG_CLICKABLE);
    } else if (level != LEVEL_OFF && s_catcher) {
        lv_obj_delete(s_catcher);
        s_catcher = NULL;
    }
    if (level != s_level) ESP_LOGI(TAG, "screen %s", level == LEVEL_ON ? "on" : level == LEVEL_DIM ? "dimmed" : "off");
    s_level = level;
}

static level_t wanted(void)
{
    uint32_t idle = lv_display_get_inactive_time(NULL);
    uint32_t sleep = (uint32_t)g_settings.display.sleep_after_minutes * 60000;
    uint32_t dim = (uint32_t)g_settings.display.dim_after_minutes * 60000;
    if (sleep && idle >= sleep) return LEVEL_OFF;
    if (dim && idle >= dim) return LEVEL_DIM;
    return LEVEL_ON;
}

static void on_timer(lv_timer_t *t)
{
    level_t level = wanted();
    if (level != s_level) set_level(level);
}

void power_start(void)
{
    set_level(LEVEL_ON);
    lv_timer_create(on_timer, CHECK_MS, NULL);
}

power_level_t power_level(void)
{
    return s_level;
}

void power_apply(void)
{
    set_level(wanted());
}
