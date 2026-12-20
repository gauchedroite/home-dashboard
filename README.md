# home-dashboard

Family kitchen dashboard for the M5Stack **Tab5** (1200×768), built with **LVGL**. The UI is in French (fr-CA).

## Screens

- **Accueil** — header with the date and weather forecast; three meal lists (déjeuner, dîner, souper) of up to 6 food types each, with a checkbox to log intake; ‹ › to browse past days; optional 1–6 button bar (a small keyboard can replace it).
- **Horaire** — tapping the header opens a 2-week calendar: work shifts (day / night), vacations and pedagogical days.
- **Détails de l'aliment** — tapping a food type shows examples, health benefits and the last 7 days.
- **Historique** — 7-day intake grid per meal.
- **Paramètres** — Wi-Fi, API server URL, refresh rate, Bluetooth speaker, volume, luminosity, theme, button bar, time zone.

Design mockups: [Suivi quotidien – écrans M5Tab5](https://claude.ai/artifact/2Yp7k4nHFmYavHxwjYQdDr)

## Notes

- LVGL's built-in Montserrat fonts are ASCII-only: regenerate them with `lv_font_conv` for the range `0x20-0x7F,0xA0-0xFF` (plus `’ – •`) so French accents render.
