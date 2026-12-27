# firmware

Tab5 (ESP32-P4) + LVGL application. ESP-IDF 5.5, Espressif's `m5stack_tab5` board support package, LVGL 9 through `esp_lvgl_port`.

## Build and flash (Mac mini)

One-time setup from the repo root: `./scripts/setup-mac.sh` (Homebrew tools, ESP-IDF `release/v5.5` in `~/esp/esp-idf`, the ESP32-P4 toolchain, Node for the API).

```sh
. ~/esp/esp-idf/export.sh                      # every new shell
cd firmware
idf.py build                                   # first build downloads the components
idf.py -p /dev/cu.usbmodem* flash monitor      # Tab5 on USB-C; Ctrl-] quits the monitor
```

Works over SSH: build, flash and the serial monitor need no display on the Mac.

- Commit `dependencies.lock` after the first build: it pins the component versions the build picked.
- `sdkconfig` is generated and ignored; project settings go in [sdkconfig.defaults](sdkconfig.defaults). After changing it, `idf.py fullclean` (or delete `sdkconfig`) so it is re-read.
- The Tab5 has ESP32-P4 chip revision v1.0, hence `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y`. If the boot log shows a `v3.x` chip, remove that line.
- The display is 1280×720 landscape; the panel is 720×1280 portrait natively and the app rotates it (`bsp_display_rotate`).

### Status

[main/main.c](main/main.c) mounts the microSD card, loads the settings ([main/settings.c](main/settings.c)), applies the brightness and time zone, joins Wi-Fi ([main/wifi.c](main/wifi.c)), sets the clock ([main/clock.c](main/clock.c)) and shows Accueil ([main/ui_home.c](main/ui_home.c)) with the data from the API ([main/api.c](main/api.c)). Horaire ([main/ui_schedule.c](main/ui_schedule.c)) shows this week and next, Détails ([main/ui_details.c](main/ui_details.c)) one food's information, Historique ([main/ui_history.c](main/ui_history.c)) the last 7 days per meal. Paramètres ([main/ui_settings.c](main/ui_settings.c)) changes the settings, saves them to the card and applies them without a restart.

The board support package logs "Long filenames on SD card are disabled" at every boot: it tests a setting ESP-IDF 5.5 no longer has. Long names are on (`CONFIG_FATFS_LFN_HEAP` in sdkconfig.defaults).

Every screen of the mockup is done. Still open: audio (volume, tap sound), the 1–6 button bar, and the 6-key keyboard (not decided).

### Wi-Fi

The ESP32-P4 has no radio: Wi-Fi goes through the ESP32-C6, which runs Espressif's esp_hosted firmware and is reached over SDIO. On the P4 side, `esp_wifi_remote` forwards the usual `esp_wifi_*` calls to it, so the code is plain ESP-IDF Wi-Fi.

- Versions and pins match M5Stack's own Tab5 firmware ([M5Tab5-UserDemo](https://github.com/m5stack/M5Tab5-UserDemo)): `esp_hosted` 2.12.12, `esp_wifi_remote` 1.6.4; SDIO slot 1, CLK 12, CMD 13, D0–D3 11/10/9/8, C6 reset on GPIO 15 (sdkconfig.defaults). The component defaults are for Espressif's P4 dev board and do not work on the Tab5.
- The C6 is powered through the IO expander (`bsp_feature_enable(BSP_FEATURE_WIFI, true)`); esp_hosted resets it on `esp_wifi_init()`.
- Credentials come from `settings.json` (or Paramètres, which saves them there); the Wi-Fi stack is set to RAM storage, so they are not copied into NVS.
- The stack starts even with no `wifi.ssid`, so Paramètres can scan and join a network without a restart.
- After a disconnect it retries after 1 s, 2 s, 4 s … up to 60 s, forever. The screen shows: connecting, connected (with the IP), wrong password, network not found, or a C6 error (no retry: restart needed).
- The C6 on this Tab5 runs its factory firmware, which reports version 0.0.0: esp_hosted logs "Version mismatch … Upgrade co-proc". Wi-Fi works anyway. If RPC timeouts show up, update the C6 with the esp_hosted 2.12.12 image in M5Tab5-UserDemo (`platforms/tab5/wifi_c6_fw`, see M5Stack's "Tab5 Internal Wi-Fi Module Restore Factory Firmware" guide).

### Clock

- SNTP against `pool.ntp.org`, started each time Wi-Fi gets an address (lwIP waits a long time to retry a request sent before the network is up), then re-synced every hour. First sync: about 11 s after boot.
- The time zone is `time.timezone` from settings.json, applied at boot. Until the first sync the screen shows « -- h -- ».
- Text comes from [main/fr_format.c](main/fr_format.c): « 14 h 05 » (always 24 h), « Sam. 19 déc. », « Mar. 1er déc. ».
- Not used yet: the Tab5's RX8130CE real-time clock (battery-backed). The BSP has no driver for it; reading it at boot would give the time before Wi-Fi is up, or without Wi-Fi.

### Accueil

- Layout from [DESIGN.md](DESIGN.md) and the mockup: header (shift circle, date, time, « JOUR PASSÉ » below on a past day, weather, ‹ › Historique Paramètres), offline banner, the meal cards: AM (one column, up to 7 rows) and PM (two columns wide, up to 14 rows: 7, then the next 7 on the right). With 3 meals each gets one column of 7 ([main/dashboard.c](main/dashboard.c), `dash_card_columns()`).
- The time is « 14:35 » (HH:MM, always 24 h: the device has no 12 h mode), 44 px, between the date and the weather; « --:-- » until the clock is set. The mockup's second forecast tile was dropped to make room: the gap is 176 px, the time 108 px.
- Weather icons are FontAwesome glyphs in `font_weather_56` (one per `weather.icon`, codes in `components/fonts/include/fonts.h`), drawn white like the mockup's line icons.
- A checkbox changes on screen at once and goes into the queue (see Offline). The API task sends the queue before each fetch, so a fetch never brings back the old value; pending changes are also laid over any fetched or cached day.
- ‹ › fetch `/dashboard?date=`; › is disabled on today. A past day left alone for 5 minutes goes back to today. Just after midnight (once the clock is set) today is fetched again.
- The banner shows one cause, in this order: a settings problem (no card, no or bad `settings.json`, no `api.url`), the Wi-Fi state, then « Serveur injoignable »; then how old the data is, and whether changes are waiting.
- LVGL's own memory pool is 512 KB in PSRAM ([config/lv_attr.h](config/lv_attr.h), included from LVGL's headers through `CONFIG_LV_ATTRIBUTE_CUSTOM_INCLUDE`). It was 64 KB of internal RAM, which Accueil alone filled: a full pool fails silently, and a large glyph that can't get its buffer is drawn only in part (the weather icon once showed its top third). The repeated parts still use shared `lv_style_t`s, as DESIGN.md asks. The boot log prints the pool use after Accueil is built: 8% today.
- The header's date, time and weather area opens Horaire; a category's name (the whole row left of its box) opens Détails.
- The Historique button opens Historique.
- Not done: the 1–6 button bar (the 6-key keyboard is not decided).

### Horaire

- Layout from the mockup: header (Retour, « 14 au 27 déc. », legend chips), weekday names, then 14 day cells, Sunday of this week to Saturday of next week (weeks start on Sunday, like the family's paper calendars). Each cell: day number, « Aujourd’hui » on today, shift chip (Jour / Nuit with hours, Vacances; nothing on a day off), school at the bottom (a coloured chip for « Pédago. », plain text for École, nothing on weekends and holidays). Past days are on `#ECE9E2`.
- Data: `GET /schedule?from=<Sunday>&days=14` ([main/schedule.c](main/schedule.c)), fetched by the API task right after each good `/dashboard` (the Sunday comes from the server's today), and once more when Horaire opens. Cached in `cache/schedule.json` like the dashboard; offline, the last one is shown under « Hors ligne · dernier horaire reçu ». A cached file from before weeks started on Sunday is ignored.
- Left open for 5 minutes without a touch, it goes back to Accueil.

### Détails

- Layout from the mockup: header (Retour, category name, meal chip, « Noté aujourd’hui » with the box, or « Noté sam. 19 déc. » on a past day), the API's sections as cards in two columns, each card under the shorter one (scrolling if many). The API's `last7` is not shown.
- Sections ([main/category.c](main/category.c)): `text` is a paragraph; `items` show as chips when all are 24 characters or fewer (characters, not bytes), otherwise as a bulleted list. At most 8 sections of 12 items are kept.
- Data: `GET /categories/{id}?date=<the day Accueil shows>`, fetched when Détails opens, from its own task (not the API task), so a slow server never holds up Accueil. Not cached: offline it says « Détails indisponibles : serveur injoignable ».
- The box works like Accueil's (same queue, sent at once, works offline).
- Left open for 5 minutes without a touch, it goes back to Accueil.

### Historique

- Layout from the mockup: header (Retour, « Historique », ‹ « 14 au 20 déc. » ›), then one table per meal: the meal's colour on the left, a row per category, a column per day (« Aujourd’hui » for today), ✓ in a 34 px teal circle or a grey –. › stops at the week ending today. Many categories scroll.
- Data: `GET /history?to=<day>&days=7` ([main/history.c](main/history.c)), fetched when the screen opens or the week changes, from its own task. Rows: the categories each meal offers, then removed ones logged that week (at most 20 per meal). Boxes not yet sent show once the queue goes out (opening Historique sends it).
- The week ending today is saved to `cache/history.json` and shown offline under « Hors ligne · dernier historique reçu »; older weeks need the server.
- Left open for 5 minutes without a touch, it goes back to Accueil.

### Paramètres

- Layout from the mockup: header (Retour, title, « Les modifications sont enregistrées automatiquement »), then 3 columns: Wi-Fi and Serveur API · Affichage and Audio · Entrées, Date et heure, firmware version and Redémarrer.
- Every change is saved at once ([main/settings.c](main/settings.c) `settings_save`, the tmp/bak/rename rule below) and applied without a restart, through `app_settings_changed()` in [main/main.c](main/main.c). Without a card, changes apply until the next restart and the header says so.
- Text fields (network name, password, server URL) open a full-screen editor with LVGL's keyboard. A server address without `http://` gets it, and a new address is tested at once.
- Wi-Fi: « Rechercher » scans (a few seconds; it can fail while the C6 is busy connecting), choosing a network asks its password, « Autre réseau… » takes a hidden network's name.
- Applied at once: Wi-Fi network, server URL and refresh rate, brightness (live while dragging, saved on release), dim and screen-off times, time zone.
- Stored only, nothing uses them yet: volume and tap sound (audio is not set up), button bar (not built). « Clavier 6 touches » always shows « Non connecté ».
- Batterie ([main/battery.c](main/battery.c)): voltage and current from the Tab5's INA226 (I2C 0x41, 5 mΩ shunt, M5Stack's settings from M5Tab5-UserDemo), read every second, then the mean current per screen level (allumé, atténué, éteint) since boot, also logged every minute. Positive is discharge; « En charge » shows when more than 20 mA goes in, and those readings stay out of the means. Measure unplugged. Charging from USB-C is off by default: `battery_start()` sets CHG_EN (P7 of the IO expander at 0x44), with the 1000 mA setting (nCHG_QC_EN, P5, low), about 730 mA measured; at the 500 mA setting the charger does not start. It only charges while the firmware runs. The level on Accueil is estimated from the voltage (`level_percent()`), corrected for the current and averaged over a minute: there is no fuel gauge, so give or take 10 %.
- « Redémarrer » needs a second tap within 4 s.
- Retour also wakes the API task: pending changes go out and `/dashboard` is fetched, a manual refresh.
- Screen power ([main/power.c](main/power.c)): after `display.dim_after_minutes` without a touch the backlight drops to 5 %, after `display.sleep_after_minutes` it turns off. While it is off, a transparent layer catches the first touch, which only wakes the screen.
- While it is off LVGL does not redraw; the whole screen is redrawn before the backlight comes back. The panel itself stays on: on the ST7123 (this Tab5) touch and display are one chip, and the display-off command stops touch too, so nothing could wake the screen (tested). The ST7123 has no sleep-in command either.
- While it is off the CPU runs at 40 MHz instead of 360 (`esp_pm_configure`, `CONFIG_PM_ENABLE`): éteint went from 86 to 71 mA. The DPI driver holds a max-CPU-speed lock while the panel exists, so lowering the maximum is the only way. Below 360 MHz the DPI DMA can't read the frame buffer from PSRAM fast enough: about 24 "lcd.dsi: … underrun happens" errors a second on the serial console while the screen is off. Harmless (nothing is shown, touch still wakes it); they come from an ISR log that `esp_log_level_set` can't silence. Light sleep is impossible: the MIPI DSI bus forbids it while the panel exists.
- Internal RAM is tight (esp_hosted takes most of it). Power management's light-sleep code in IRAM made the boot loop (no stack for the timer task), so the `*_SLP_IRAM_OPT` options are off and FreeRTOS code runs from flash (`sdkconfig.defaults`).
- Wi-Fi power saving was measured and dropped: with the screen off the device draws 71 mA (unplugged, about 41 h on a full battery) with Wi-Fi left as is, with `WIFI_PS_MAX_MODEM` and a listen interval of 10 (the C6 already runs `WIFI_PS_MIN_MODEM` by default), and with `esp_wifi_stop()` while the screen is off (reconnecting took about 4.5 s on wake). The rest is the panel, which stays on for touch, the DPI stream from PSRAM, the P4 and the C6 themselves, and the regulators. Cutting the C6's power or deep sleep (needs a wake key on GPIO 0–7 or 14) are what is left.

### Dashboard fetch

- `GET {api.url}/dashboard` (no `date`: the server's today) as soon as Wi-Fi has an address, then every `api.refresh_minutes`. After a failure it retries every minute (or at the refresh rate if shorter).
- The response is parsed into fixed-size structs (`dashboard_t`): unknown enum values become `UNKNOWN`, `null` temperatures `DASH_NONE`, long names are cut on a UTF-8 character boundary. Ids must fit whole (47 bytes) or the item is skipped, since they are sent back in `PUT /intake`. Only the categories a meal's card shows are kept: 7, or 14 for a 2-column card.
- Each good response is saved to `cache/dashboard.json` on the card (written to `dashboard.tmp`, then renamed; skipped when unchanged). At boot that copy is shown before Wi-Fi is up, marked offline until a fetch succeeds.
- Internal RAM is tight: esp_hosted takes most of it before `app_main`, and adding about 8 KB of static buffers once made the idle task fail to allocate at boot (`assert failed: vApplicationGetIdleTaskMemory`). Large static buffers go to PSRAM with `EXT_RAM_BSS_ATTR` (`CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY`); the boot log prints the free internal RAM.
- ESP-IDF's HTTP client logs a few `E` lines when the server refuses the connection: expected while the Mac mini is down.

### Fonts

[components/fonts](components/fonts) holds the fr-CA fonts (sizes and characters: [DESIGN.md](DESIGN.md)). Every label uses them: the screen's default is `font_fr_20`, and LVGL's built-in fonts are only kept as LVGL's own fallback.

- `source/`: Montserrat Medium and Bold from the [Montserrat project](https://github.com/JulietaUla/Montserrat), and the FontAwesome file LVGL builds its icons from (lvgl `release/v9.4`, `scripts/built_in_font`). All SIL Open Font License 1.1: see `Montserrat-OFL.txt` (full licence text) and `FontAwesome-LICENSE.txt`.
- `src/`: the generated C files, committed: building the firmware does not need Node.
- To add a size or a character: edit [components/fonts/generate.sh](components/fonts/generate.sh), run it (needs Node; it fetches `lv_font_conv` 1.5.3 with npx), add the declaration to `include/fonts.h`, and commit `src/`.
- Together the 11 fonts take about 470 KB of flash.

## Settings (microSD)

Settings live in `settings.json` at the root of the microSD card. [settings.json](settings.json) is an example: copy it to the card and fill in the Wi-Fi and API values before the first boot.

| Field | Type | Default | Notes |
|---|---|---|---|
| `version` | int | `1` | File format version, for future migrations. |
| `wifi.ssid` | string | `""` | Empty: the device starts offline and shows the Wi-Fi setting. |
| `wifi.password` | string | `""` | Stored in plain text on the card. |
| `api.url` | string | `""` | Base URL of the API, no trailing slash. |
| `api.refresh_minutes` | int | `15` | How often `/dashboard` is polled. 1–1440. |
| `display.brightness` | int | `70` | Percent, 10–100. |
| `display.dim_after_minutes` | int | `2` | Idle time before the screen dims. `0` = never. |
| `display.sleep_after_minutes` | int | `10` | Idle time before the screen turns off (battery). Any key or touch wakes it. `0` = never. |
| `audio.volume` | int | `40` | Percent, 0–100. Built-in speaker. |
| `audio.tap_sound` | bool | `false` | |
| `input.show_button_bar` | bool | `false` | Shows the on-screen 1–6 bar on Accueil. Off by default: the 6-key keyboard replaces it. |
| `time.timezone` | string | `"EST5EDT,M3.2.0,M11.1.0"` | POSIX TZ string (what `setenv("TZ", …)` expects), not an IANA name. This one is Eastern time (Montréal, Toronto). |

### Rules

- **Read once at boot**, keep in RAM. A missing field takes its default; an unknown field is ignored (and kept when the file is saved).
- **No card or invalid JSON:** start with all defaults and show « Carte microSD absente » or « settings.json invalide ». Never block on it.
- **Out-of-range values** are clamped to the nearest valid value.
- **Saving** (from the Paramètres screen): write `settings.tmp`, rename the current file to `settings.bak`, then rename `settings.tmp` to `settings.json`. At boot, if `settings.json` is missing or invalid but `settings.bak` is valid, use the backup.
- Save when a change is finished (switch toggled, slider released, field confirmed), not continuously.

## Offline

- The last `/dashboard`, `/schedule` and `/history` responses are cached on the SD card (`cache/`) and shown with « hors ligne » when the server can't be reached.
- Checkbox changes are applied on screen at once and saved in `cache/queue.jsonl` (one JSON object per line, rewritten through a temporary file on each change; a second change to the same box replaces the first). The queue is sent in order when the server is back; `PUT /intake` is idempotent, so resending is safe. A 4xx answer (e.g. a category since removed) drops the change; no answer or a 5xx keeps it for the next try, every minute.
