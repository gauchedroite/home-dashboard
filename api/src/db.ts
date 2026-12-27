import { mkdirSync } from 'node:fs';
import { dirname } from 'node:path';
import { DatabaseSync } from 'node:sqlite';

const SCHEMA = `
CREATE TABLE IF NOT EXISTS meals (
  id       TEXT PRIMARY KEY,
  name     TEXT NOT NULL,
  color    TEXT NOT NULL,
  position INTEGER NOT NULL
);

-- A category is never deleted, only deactivated, so old intake keeps its name.
CREATE TABLE IF NOT EXISTS categories (
  id       TEXT PRIMARY KEY,
  name     TEXT NOT NULL,
  sections TEXT NOT NULL DEFAULT '[]',  -- JSON: [{ title, items? , text? }]
  active   INTEGER NOT NULL DEFAULT 1
);

CREATE TABLE IF NOT EXISTS meal_categories (
  meal_id     TEXT NOT NULL REFERENCES meals(id),
  category_id TEXT NOT NULL REFERENCES categories(id),
  position    INTEGER NOT NULL,
  PRIMARY KEY (meal_id, category_id)
);

-- One row per checked box; unchecking deletes the row.
CREATE TABLE IF NOT EXISTS intake (
  date        TEXT NOT NULL,
  meal_id     TEXT NOT NULL REFERENCES meals(id),
  category_id TEXT NOT NULL REFERENCES categories(id),
  PRIMARY KEY (date, meal_id, category_id)
);

-- The daughter's work. No row = off.
CREATE TABLE IF NOT EXISTS shifts (
  date       TEXT PRIMARY KEY,
  type       TEXT NOT NULL CHECK (type IN ('day', 'night', 'vacation', 'off')),
  start_time TEXT,
  end_time   TEXT
);

-- The grand-daughter's exceptions. No row = school on weekdays, weekend otherwise.
CREATE TABLE IF NOT EXISTS school_days (
  date   TEXT PRIMARY KEY,
  status TEXT NOT NULL CHECK (status IN ('school', 'pedagogical', 'holiday', 'weekend'))
);

-- Meal names are only set here; the upsert renames them in existing databases.
INSERT INTO meals (id, name, color, position) VALUES
  ('dejeuner',     'AM', '#B45309', 1),
  ('diner-souper', 'PM', '#0E6E63', 2)
ON CONFLICT (id) DO UPDATE SET name = excluded.name;
`;

export function openDb(path: string): DatabaseSync {
  if (path !== ':memory:') mkdirSync(dirname(path), { recursive: true });
  const db = new DatabaseSync(path);
  db.exec('PRAGMA foreign_keys = ON; PRAGMA journal_mode = WAL;');
  db.exec(SCHEMA);
  mergeDinerSouper(db);
  return db;
}

// December 2026: Dîner and Souper became one meal, diner-souper (shown as PM). Their foods (Dîner's
// first, a food in both kept once) and logged boxes move to it; then they are deleted.
// Does nothing once done.
function mergeDinerSouper(db: DatabaseSync): void {
  if (!db.prepare("SELECT 1 FROM meals WHERE id IN ('diner', 'souper')").get()) return;
  db.exec(`
    BEGIN;
    INSERT OR IGNORE INTO meal_categories (meal_id, category_id, position)
      SELECT 'diner-souper', category_id,
             (SELECT COALESCE(MAX(position), 0) FROM meal_categories WHERE meal_id = 'diner-souper')
             + ROW_NUMBER() OVER (ORDER BY meal_id = 'souper', position)
      FROM meal_categories WHERE meal_id IN ('diner', 'souper');
    INSERT OR IGNORE INTO intake (date, meal_id, category_id)
      SELECT date, 'diner-souper', category_id FROM intake WHERE meal_id IN ('diner', 'souper');
    DELETE FROM intake WHERE meal_id IN ('diner', 'souper');
    DELETE FROM meal_categories WHERE meal_id IN ('diner', 'souper');
    DELETE FROM meals WHERE id IN ('diner', 'souper');
    COMMIT;
  `);
}
