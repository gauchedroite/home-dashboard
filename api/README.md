# api

Server the Tab5 gets all its data from. The firmware holds no content: weather, schedule, food categories, food details and the intake log all come from here.

## Running it

Needs Node.js 24 or newer (it runs the TypeScript directly and uses the built-in `node:sqlite`). No runtime dependencies.

```sh
npm install      # dev tools only (TypeScript, for `npm run check`)
npm run seed     # optional: sample categories, shifts and intake
npm start        # or `npm run dev` to restart on file changes
npm test
npm run check    # type check
```

Environment variables: `PORT` (default `8080`), `DB_PATH` (default `data/home-dashboard.db`), `EC_CITY` (Environment Canada city page id, default `qc-126` = Gatineau), `WEATHER_MINUTES` (how often the forecast is fetched, default `30`).

## Running it on the Mac mini

[scripts/api-service.sh](../scripts/api-service.sh) installs the server as a launchd daemon (`local.home-dashboard.api`): it starts at boot even when nobody is logged in (the Mac mini restarts by itself after a power cut, but does not log in), restarts if it stops, and runs as the user who installed it, from this folder, on port 8080.

```sh
sudo ./scripts/api-service.sh install     # also to update it after changing the script
sudo ./scripts/api-service.sh restart     # after a git pull or `brew upgrade node`
./scripts/api-service.sh status           # running, last exit code, answering on 8080?
./scripts/api-service.sh logs             # ~/Library/Logs/home-dashboard-api.log
sudo ./scripts/api-service.sh uninstall   # keeps data/ and the log
```

- The database is `api/data/home-dashboard.db` in this checkout: back up that folder. It starts empty; fill it from `/admin` (or `npm run seed` for sample data).
- While the service runs, `npm start` / `npm run dev` fail on port 8080: stop the service, or use `PORT=8081 npm run dev`.
- The Mac mini must not sleep (System Settings › Energy: prevent automatic sleeping); `pmset -g` should show `sleep 0`. It does today, and `autorestart 1`.
- The log grows by one line per request (a few hundred a day): no rotation set up.

## Admin page

Open `http://<mac-mini>:8080/admin` from the laptop. French, plain HTML forms, no login (home network only).

- **Horaire:** 4 weeks at a time, starting on a Sunday (like the family's paper calendars). Per day: the daughter's shift (Congé, Jour, Nuit, Vacances) with hours, and the grand-daughter's school day. Empty hours default to 07:00–15:00 for a day shift and 23:00–07:00 for a night shift. School « Auto » means school on weekdays and weekend on Saturday and Sunday, so only the exceptions need entering (pedagogical days, school holidays).
- **Aliments:** the categories each meal offers, in display order (↑ ↓, Retirer, Ajouter), with a warning past what the tablet shows (7, or 14 for Dîner/Souper). Each category has a name, the meals that offer it and its detail sections, written as text:

  ```
  ## Ce qui compte
  - Pommes
  - Poires

  ## Portion suggérée
  1 fruit moyen, ou ½ tasse de fruits coupés.
  ```

  `## ` starts a section; `- ` lines make a list; other lines make a paragraph. A section is a list or a paragraph, not both.
- A category is never deleted, only deactivated: it leaves the tablet but stays in the history. It can be reactivated.

## Server

- Runs on the Mac mini, home LAN only, no authentication. Give the Mac mini a fixed IP (DHCP reservation) so `api.url` in `settings.json` stays valid.
- SQLite for everything entered by hand: food categories and their details, intake log, shifts, pedagogical days.
- **Admin web page** (served by the same server, used from the laptop or a phone; below 640 px wide each schedule day stacks and buttons grow to 44 px): enter the daughter's shifts, pedagogical days, food categories per meal and their detail sections. Admin routes are separate from the device endpoints below and can change freely.
- **Weather:** the server fetches Environment Canada's city page for **Gatineau, QC** (`https://api.weather.gc.ca/collections/citypageweather-realtime/items/qc-126?f=json`) at startup and every 30 minutes, keeps the latest in memory, and maps Environment Canada's icon codes (0–48) to the `weather.icon` values below. If a fetch fails, the previous forecast is kept. The device never calls Environment Canada.
- Intake is one log per household: no person field anywhere.

## Conventions

- JSON over HTTP, UTF-8. Dates are `YYYY-MM-DD`, in the household's time zone.
- Text the screen shows (names, details) comes ready to display in French. Things the firmware styles (weather icon, shift type, school status) come as enums, so the firmware picks the label, colour and icon.
- Ids are stable strings. A category that is removed keeps its id in old intake records, so history still shows it.
- Two meals: Déjeuner (`dejeuner`) and Dîner/Souper (`diner-souper`). Until December 2026 there were three (`dejeuner`, `diner`, `souper`); the server merges Dîner and Souper into Dîner/Souper when it opens an older database (foods and logged boxes move over).
- Lists are short by design: at most 7 categories per meal, 14 for the second of 2 meals (its card on Accueil is 2 columns wide). The firmware shows the first 7 or 14 if there are more.

## Endpoints

| Method | Path | Screen |
|---|---|---|
| GET | `/dashboard?date=2026-12-19` | Accueil (header + the meals for that day) |
| PUT | `/intake/{date}/{mealId}/{categoryId}` | Checkbox on Accueil or Détails |
| GET | `/categories/{categoryId}?date=2026-12-19` | Détails de l'aliment |
| GET | `/schedule?from=2026-12-14&days=14` | Horaire |
| GET | `/history?to=2026-12-19&days=7` | Historique |

### GET /dashboard

`date` defaults to today. Polled at the refresh rate, and on ‹ › for past days.

```json
{
  "date": "2026-12-19",
  "weather": {
    "now": { "icon": "snow", "temp": -4, "text": "Faible neige" },
    "today": { "min": -9, "max": -2 },
    "forecast": [
      { "date": "2026-12-20", "icon": "cloudy", "min": -10, "max": -6 },
      { "date": "2026-12-21", "icon": "clear", "min": -8, "max": -3 }
    ]
  },
  "shift": { "type": "night", "start": "23:00", "end": "07:00" },
  "meals": [
    {
      "id": "dejeuner",
      "name": "Déjeuner",
      "color": "#B45309",
      "categories": [
        { "id": "fruits", "name": "Fruits", "checked": true },
        { "id": "grains-entiers", "name": "Grains entiers", "checked": false }
      ]
    }
  ]
}
```

- `weather.icon`: `clear | partly-cloudy | cloudy | rain | snow | sleet | storm | fog`.
- `weather` is `null` for a past `date`, and when the server has no forecast yet (just started, Environment Canada unreachable).
- `weather.now` is `null` when Environment Canada has no current observation. `today.min`, `today.max`, `forecast[].min` and `forecast[].max` can be `null` (e.g. in the evening, today's high is no longer forecast).
- `forecast` lists up to 5 days after today; the Accueil design shows the first 2.
- `shift.type`: `day | night | vacation | off`. `start`/`end` are `null` for `vacation` and `off`.
- `meals` order is display order. A meal with no categories is still sent, with an empty list.

### PUT /intake/{date}/{mealId}/{categoryId}

```json
{ "checked": true }
```

Returns `204`. Idempotent, so the firmware can retry after a Wi-Fi drop. Writes for a category that no longer exists return `404`.

### GET /categories/{categoryId}

Details are a list of sections, so new kinds of information need no firmware change.

```json
{
  "id": "fruits",
  "name": "Fruits",
  "sections": [
    { "title": "Ce qui compte", "items": ["Pommes", "Petits fruits", "Oranges"] },
    { "title": "Bienfaits pour la santé", "items": ["Les fibres favorisent la digestion et la satiété."] },
    { "title": "Portion suggérée", "text": "1 fruit moyen, ou ½ tasse de fruits coupés." }
  ],
  "last7": [
    { "date": "2026-12-13", "checked": true }
  ]
}
```

- A section has `items` (shown as a list or chips) or `text` (a paragraph), not both.
- `last7` covers the 7 days ending on `date` (default today), counting a day as checked if the category was logged at any meal.

### GET /schedule

```json
{
  "days": [
    { "date": "2026-12-18", "shift": { "type": "night", "start": "23:00", "end": "07:00" }, "school": "pedagogical" },
    { "date": "2026-12-19", "shift": { "type": "night", "start": "23:00", "end": "07:00" }, "school": "weekend" }
  ]
}
```

- One person per field: `shift` is the daughter's work, `school` is the grand-daughter's day.
- `school`: `school | pedagogical | holiday | weekend`.

### GET /history

Names come with the data, so categories that have since been removed still show.

```json
{
  "dates": ["2026-12-13", "2026-12-14", "2026-12-15", "2026-12-16", "2026-12-17", "2026-12-18", "2026-12-19"],
  "meals": [
    {
      "id": "dejeuner",
      "name": "Déjeuner",
      "color": "#B45309",
      "rows": [
        { "id": "fruits", "name": "Fruits", "checked": [true, true, false, true, true, false, true] }
      ]
    }
  ]
}
```

`rows` holds every category logged or offered in the range; `checked[i]` matches `dates[i]`.

## Not from the API

Settings stay on the device, in `settings.json` on the microSD card (see [../firmware/README.md](../firmware/README.md)): Wi-Fi, API server URL, refresh rate, Bluetooth speaker, volume, luminosity, theme, button bar, time zone. The device needs them before it can reach the API.
