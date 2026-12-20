// home-dashboard firmware: first step only proves the toolchain, the board support
// package, the display, LVGL and the microSD card work together.
#include <stdbool.h>
#include <sys/stat.h>
#include <dirent.h>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "lvgl.h"

static const char *TAG = "home-dashboard";

void app_main(void)
{
    // settings.json lives at the root of the microSD card (see firmware/README.md).
    bool has_settings = false;
    bool has_card = bsp_sdcard_mount() == ESP_OK;
    if (has_card) {
        struct stat st;
        has_settings = stat(BSP_SD_MOUNT_POINT "/settings.json", &st) == 0;
        if (!has_settings) {
            // Help find a misnamed file (e.g. settings.json.txt) or one in a folder.
            DIR *dir = opendir(BSP_SD_MOUNT_POINT);
            for (struct dirent *e; dir && (e = readdir(dir));) {
                ESP_LOGI(TAG, "card root: %s", e->d_name);
            }
            if (dir) closedir(dir);
        }
    } else {
        ESP_LOGW(TAG, "microSD card not mounted");
    }
    ESP_LOGI(TAG, "settings.json %s", has_settings ? "found" : "missing");

    // The panel is 720x1280 portrait natively; the app runs in landscape (1280x720).
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * 64,
        .double_buffer = true,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .sw_rotate = true,
        },
    };
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    bsp_display_backlight_on();

    bsp_display_lock(0);
    bsp_display_rotate(disp, LV_DISPLAY_ROTATION_90);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xF3F1EC), 0);

    // Built-in Montserrat is ASCII only: no accents until the fr-CA fonts are generated.
    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "home-dashboard");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1C1F23), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -40);

    lv_obj_t *status = lv_label_create(scr);
    lv_label_set_text(status, !has_card      ? "Carte microSD absente"
                              : has_settings ? "settings.json: OK"
                                             : "settings.json: absent");
    lv_obj_set_style_text_font(status, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(status, lv_color_hex(has_settings ? 0x0E6E63 : 0xB45309), 0);
    lv_obj_align(status, LV_ALIGN_CENTER, 0, 40);

    bsp_display_unlock();
}
