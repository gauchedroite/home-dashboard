// fr-CA fonts: Montserrat with Latin-1, Œ œ and French punctuation (see generate.sh).
// The regular fonts also carry LVGL's icons (LV_SYMBOL_*); the bold ones do not.
#pragma once

#include "lvgl.h"

LV_FONT_DECLARE(font_fr_14)
LV_FONT_DECLARE(font_fr_16)
LV_FONT_DECLARE(font_fr_18)
LV_FONT_DECLARE(font_fr_20)
LV_FONT_DECLARE(font_fr_24)
LV_FONT_DECLARE(font_fr_28)
LV_FONT_DECLARE(font_fr_32)
LV_FONT_DECLARE(font_fr_44)

LV_FONT_DECLARE(font_fr_bold_24)
LV_FONT_DECLARE(font_fr_bold_26)
LV_FONT_DECLARE(font_fr_bold_28)
LV_FONT_DECLARE(font_fr_bold_32)

// Icon fonts (FontAwesome 5 Solid only): draw with a label, coloured by text_color.
LV_FONT_DECLARE(font_weather_56)
LV_FONT_DECLARE(font_icons_28)

// font_weather_56, one per weather.icon value.
#define WEATHER_CLEAR "\xEF\x86\x85"         // U+F185 sun
#define WEATHER_PARTLY_CLOUDY "\xEF\x9B\x84" // U+F6C4 cloud-sun
#define WEATHER_CLOUDY "\xEF\x83\x82"        // U+F0C2 cloud
#define WEATHER_RAIN "\xEF\x9C\xBD"          // U+F73D cloud-rain
#define WEATHER_SNOW "\xEF\x8B\x9C"          // U+F2DC snowflake
#define WEATHER_SLEET "\xEF\x9C\xBB"         // U+F73B cloud-meatball
#define WEATHER_STORM "\xEF\x83\xA7"         // U+F0E7 bolt
#define WEATHER_FOG "\xEF\x9D\x9F"           // U+F75F smog
#define WEATHER_UNKNOWN "\xEF\x8B\x89"       // U+F2C9 thermometer-half

// font_icons_28, Accueil header buttons.
#define ICON_PREV "\xEF\x81\x93"     // U+F053 chevron-left
#define ICON_NEXT "\xEF\x81\x94"     // U+F054 chevron-right
#define ICON_HISTORY "\xEF\x82\x80"  // U+F080 chart-bar
#define ICON_SETTINGS "\xEF\x87\x9E" // U+F1DE sliders-h
