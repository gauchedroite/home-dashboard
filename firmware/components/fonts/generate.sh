#!/bin/sh
# Regenerates src/*.c from the fonts in source/. Needs Node (npx fetches lv_font_conv).
# The generated files are committed: a normal firmware build does not run this.
set -eu
cd "$(dirname "$0")"

CONV="npx -y lv_font_conv@1.5.3"

# Latin-1 (accents, « », °, ½, NBSP), Œ œ, and the punctuation macOS and phones type
# on their own: – — ‘ ’ “ ” • … ‹ › (not U+202F, the narrow no-break space: Montserrat has none)
TEXT="0x20-0x7F,0xA0-0xFF,0x152-0x153,0x2013-0x2014,0x2018-0x2019,0x201C-0x201D,0x2022,0x2026,0x2039-0x203A"

# The FontAwesome icons LVGL's own Montserrat fonts carry, so LV_SYMBOL_* keeps working
# (from lvgl scripts/built_in_font/built_in_font_gen.py, release/v9.4).
SYMBOLS="61441,61448,61451,61452,61453,61457,61459,61461,61465,61468,61473,61478,61479,61480,61502,61507,61512,61515,61516,61517,61521,61522,61523,61524,61543,61544,61550,61552,61553,61556,61559,61560,61561,61563,61587,61589,61636,61637,61639,61641,61664,61671,61674,61683,61724,61732,61787,61931,62016,62017,62018,62019,62020,62087,62099,62212,62189,62810,63426,63650"

# Same options as LVGL's built-in fonts: 4 bpp, uncompressed (faster to draw).
gen() { # name size font [with-symbols]
    name=$1 size=$2 font=$3 with=${4:-}
    set -- --no-compress --no-prefilter --bpp 4 --size "$size" --format lvgl \
        --force-fast-kern-format --lv-include lvgl.h \
        --font "source/$font" -r "$TEXT"
    if [ "$with" = symbols ]; then
        set -- "$@" --font source/FontAwesome5-Solid+Brands+Regular.woff -r "$SYMBOLS"
    fi
    echo "$name"
    $CONV "$@" -o "src/$name.c"
}

for size in 14 16 18 20 24 28 32 44; do
    gen "font_fr_$size" "$size" Montserrat-Medium.ttf symbols
done
for size in 24 26 28 32; do
    gen "font_fr_bold_$size" "$size" Montserrat-Bold.ttf
done

# Icon-only fonts (FontAwesome 5 Solid), drawn in the text colour. Codes: include/fonts.h.
icons() { # name size codes
    echo "$1"
    $CONV --no-compress --no-prefilter --bpp 4 --size "$2" --format lvgl \
        --force-fast-kern-format --lv-include lvgl.h \
        --font source/FontAwesome5-Solid+Brands+Regular.woff -r "$3" -o "src/$1.c"
}
# Weather, one per weather.icon value: sun, cloud-sun, cloud, cloud-rain, snowflake,
# cloud-meatball (sleet), bolt (storm), smog (fog), thermometer-half (unknown).
icons font_weather_56 56 0xF185,0xF6C4,0xF0C2,0xF73D,0xF2DC,0xF73B,0xF0E7,0xF75F,0xF2C9
# Accueil header buttons: chevron-left, chevron-right, chart-bar (Historique), sliders-h (Paramètres).
icons font_icons_28 28 0xF053,0xF054,0xF080,0xF1DE
