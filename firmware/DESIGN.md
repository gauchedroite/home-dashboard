# Screen design

Mockups: [Suivi quotidien – écrans M5Tab5](https://claude.ai/artifact/2Yp7k4nHFmYavHxwjYQdDr) (private design canvas, opens with the owner's claude.ai account). This file holds what the firmware needs from it, so the repo is enough to build the screens.

**Screen size:** the Tab5 is **1280×720** landscape, like the mockups. Sizes below are for 1280×720.

## Style (one `lv_style` each)

| Token | Value |
|---|---|
| Ground (screen background) | `#F3F1EC` |
| Card | `#FFFFFF`, border 2 px `#E2DED5`, radius 16 |
| Row divider | 1 px `#EEEBE4` |
| Text | `#1C1F23` |
| Muted text | `#5B616B` |
| Header | background `#1C1F23`, text `#FFFFFF`, secondary text `#C9CDD3`, buttons `#2A2E34` with 2 px `#3A3F46` border, radius 12 |
| Accent (checked, OK) | `#0E6E63` |
| Meals | AM `#B45309` · PM `#0E6E63` (the API sends each meal's colour) |
| Offline banner | background `#FEF3C7`, text `#78350F` |

- No shadows, no gradients. Radius 16 cards, 12 buttons, 8 chips.
- Touch targets ≥ 56 px. List rows 64 px. Checkbox indicator 40 px.
- **Font:** Montserrat Medium 14 / 16 / 18 / 20 / 24 / 28 / 32 / 44 (`font_fr_<size>`, with LVGL's `LV_SYMBOL_*` icons) and Montserrat Bold 24 / 26 / 28 (`font_fr_bold_<size>`, no icons), in [components/fonts](components/fonts). LVGL's built-in Montserrat is ASCII only. Characters: Latin-1 (accents, « », °, ½), Œ œ, – — ‘ ’ “ ” • … ‹ ›. Anything else (✓, emoji, U+202F narrow no-break space) does not render: use `LV_SYMBOL_OK` for ✓.
- Dates and day names are formatted in French by the firmware (« Sam. 19 déc. », « 19 h »): C has no fr-CA locale.

## Shift and school styles (from API enums)

| Value | Label | Background | Text |
|---|---|---|---|
| shift `day` | Jour + hours | `#FEF3C7` | `#92400E` |
| shift `night` | Nuit + hours | `#E0E7FF` | `#3730A3` |
| shift `vacation` | Vacances (no hours) | `#D1FAE5` | `#065F46` |
| shift `off` | nothing shown | – | – |
| school `pedagogical` | Pédago. | `#FCE7F3` | `#9D174D` |
| school `school` | École | none | `#5B616B` |
| school `weekend` / `holiday` | nothing shown | – | – |

## Screens

### Accueil (home)
- Column: header 96 px · optional offline banner 44 px · body (grows) · optional 1–6 button bar 72 px (hidden by default, `input.show_button_bar`).
- **Header:** one clickable area (shift circle, date, time, weather) opens Horaire. Battery level left of the buttons, 24 px, icon and « 82 % »: white, green `#4ADE80` with a bolt while charging, red `#F87171` at 15 % or less. Weather, centred between the time and the battery: 56 px icon (one per `weather.icon` value, a FontAwesome glyph in `font_weather_56`; LVGL's symbols have none), current temperature 44 px, nothing else. The date and, 24 px to its right, the time « 14:35 » (HH:MM, always 24 h) are both 44 px. Left of the date, a 24 px circle for the daughter's shift that day: green `#4ADE80` for `day`, orange `#F97316` for `night`, none otherwise. On the right: ‹ › (previous / next day; › disabled on today), Historique, Paramètres, 60×60 buttons.
- Past day: « JOUR PASSÉ » chip on the second line.
- **Body:** a 3-column grid, 20 px gaps: AM takes one column, PM two (its rows in 2 columns of 7, a line between them). Card header 64 px: 20 px colour square, meal name 32 px bold (no « 3 / 5 » count). Then up to 7 rows of 64 px per column: category name 32 px (opens Détails) + checkbox.

### Horaire (2-week schedule)
- Header 88 px: Retour 28 px, title « 14 au 27 déc. » 44 px, legend chips 24 px.
- Weekday row (DIM … SAM, 24 px: weeks start on Sunday, like the paper calendars), then a 7×2 grid of day cells: day number 26 px bold, « Aujourd’hui » chip on today, shift chip (label + hours), school chip at the bottom. Past days on `#ECE9E2`.

### Détails de l'aliment
- Header: Retour 28 px, category name 44 px (one line), meal chip 28 px, « Noté aujourd’hui » 28 px and its checkbox.
- Sections from the API as cards in 2 independent columns, each card under the shorter one, scrolling if needed. A section with `items` all ≤ 24 characters shows as chips; longer items as a bulleted list; `text` as a paragraph. Same size as Accueil's food names: titles 32 px bold, chips, list items and paragraphs 32 px.

### Historique
- Header: Retour 28 px, « Historique » 44 px, previous / next week with the range 28 px.
- One table per meal (coloured meal label on the left): 44 px category rows (names 28 px, one line) × 7 day columns (24 px, « Aujourd’hui » 18 px), ✓ in a 34 px teal circle or a grey –.

### Paramètres
- 3 columns of cards: Wi-Fi (network, password, status) and API server (URL, test, refresh rate) · Display (brightness, dim after, screen off after) and Audio (volume, built-in speaker) · Input (1–6 bar, 6-key keyboard status, sound on tap), Date & time (time zone; times are always 24 h), firmware version and Restart. The page scrolls.
- Header like Historique's (title 44 px), note 24 px. Card titles 28 px bold, fields, buttons (56 px high) and switch rows 24 px, field labels and details 20 px. Editor: text and keyboard 32 px.
- Saved to `settings.json` on the microSD card (see [README.md](README.md)).
