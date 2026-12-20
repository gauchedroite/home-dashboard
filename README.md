# home-dashboard

Family kitchen dashboard for the M5Stack **Tab5** (1280×720), built with **LVGL**. The UI is in French (fr-CA).

## Screens

- **Accueil** — header with the date and weather forecast; two meal lists, Déjeuner (up to 6 food types) and Dîner/Souper (up to 12, in 2 columns), with a checkbox to log intake; ‹ › to browse past days; optional 1–6 button bar (a small keyboard can replace it).
- **Horaire** — tapping the header opens a 2-week calendar: work shifts (day / night), vacations and pedagogical days.
- **Détails de l'aliment** — tapping a food type shows examples, health benefits and the last 7 days.
- **Historique** — 7-day intake grid per meal.
- **Paramètres** — Wi-Fi, API server URL, refresh rate, volume, luminosity, button bar, time zone.

Design mockups: [Suivi quotidien – écrans M5Tab5](https://claude.ai/artifact/2Yp7k4nHFmYavHxwjYQdDr)

## Layout

- [firmware/](firmware/) — Tab5 app (ESP-IDF 5.5 + M5Stack Tab5 BSP + LVGL 9). Settings come from `settings.json` on the microSD card. Screens: [firmware/DESIGN.md](firmware/DESIGN.md).
- [scripts/setup-mac.sh](scripts/setup-mac.sh) — one-time setup of the Mac mini (ESP-IDF, Node).
- [scripts/api-service.sh](scripts/api-service.sh) — runs the API as a launchd daemon on the Mac mini (see [api/README.md](api/README.md)).
- [api/](api/) — server on the Mac mini (home LAN), SQLite, plus the admin web page. The device contract is in [api/README.md](api/README.md).

## Decisions

| Topic | Decision |
|---|---|
| Intake log | One per household, not per person. |
| Input | A custom 6-key keyboard in front of the Tab5, connected to the 2×15-pin M-Bus header, will replace touch. Not built yet; until then, touch works and the on-screen 1–6 bar can be turned on. The bar starts off. |
| Power | On battery: the screen dims, then sleeps; any key or touch wakes it. |
| Offline | Show the last data received (cached on the SD card) with a « hors ligne » indicator; checkbox changes are queued and sent when the server is back. |
| Data entry | Shifts, pedagogical days, food categories and details are all entered by hand on the admin web page. |
| Weather | Environment Canada, fetched by the server. |
| Server | TypeScript on Node.js, on the Mac mini, home LAN only, no authentication. |
| Storage | SQLite on the server; microSD on the device (settings + cache). |
| Audio | Not in the first version. Internet radio later, likely through the Tab5's built-in speaker: the Tab5's wireless chip (ESP32-C6) has Bluetooth LE only, and Bluetooth speakers need classic Bluetooth. |

## Open questions

- 6-key keyboard: key map and wiring. Waiting on the hardware.

## Notes

- LVGL's built-in Montserrat fonts are ASCII-only: the firmware uses its own fr-CA fonts, generated with `lv_font_conv` (see [firmware/DESIGN.md](firmware/DESIGN.md)).
