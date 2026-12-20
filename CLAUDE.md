# home-dashboard

Family kitchen dashboard: an M5Stack Tab5 (ESP32-P4, 1280×720) shows meals to log, weather and a 2-week work/school schedule, all from an API on a Mac mini on the home LAN. UI text is French (fr-CA); code, comments and docs are English.

Read first: [README.md](README.md) (decisions, open questions), [api/README.md](api/README.md) (the device ↔ API contract), [firmware/README.md](firmware/README.md) (settings.json, offline rules, build), [firmware/DESIGN.md](firmware/DESIGN.md) (screens and styles).

## api/ — TypeScript on Node 24+, SQLite (`node:sqlite`), no runtime dependencies

- `npm start` (port 8080, admin at `/admin`), `npm run dev`, `npm run seed` (sample data), `npm test`, `npm run check` (tsc).
- On the Mac mini it runs as a launchd daemon: `sudo ./scripts/api-service.sh install|restart|uninstall`, `./scripts/api-service.sh status|logs`. Port 8080 is then taken: `PORT=8081 npm run dev`.
- `src/api.ts` = device endpoints as a pure `handle()`; `src/admin.ts` = admin HTML; `src/weather.ts` = Environment Canada (Gatineau, `qc-126`).
- Any change to a device endpoint updates `api/README.md` in the same commit.

## firmware/ — ESP-IDF 5.5, `espressif/m5stack_tab5` BSP, LVGL 9

- Setup once: `./scripts/setup-mac.sh`. Each shell: `. ~/esp/esp-idf/export.sh`.
- `cd firmware && idf.py build`, `idf.py -p /dev/cu.usbmodem* flash monitor` (Tab5 on the Mac mini's USB).
- Settings live in `settings.json` on the microSD card, not NVS. Built-in LVGL fonts have no accents.

## Not decided yet

- The 6-key keyboard (M-Bus): no key map, no wiring. Don't add one.
