// Included by every LVGL header (CONFIG_LV_ATTRIBUTE_CUSTOM_INCLUDE): puts LVGL's memory
// pool (its only "large RAM array") in PSRAM. Internal RAM is short (esp_hosted takes most
// of it), and a full pool fails silently: a glyph that can't get its buffer is cut off.
#pragma once

#include "esp_attr.h"

#define LV_ATTRIBUTE_LARGE_RAM_ARRAY EXT_RAM_BSS_ATTR
