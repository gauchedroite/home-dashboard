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

INSERT OR IGNORE INTO meals (id, name, color, position) VALUES
  ('dejeuner', 'Déjeuner', '#B45309', 1),
  ('diner',    'Dîner',    '#0E6E63', 2),
  ('souper',   'Souper',   '#4338CA', 3);
`;

export function openDb(path: string): DatabaseSync {
  if (path !== ':memory:') mkdirSync(dirname(path), { recursive: true });
  const db = new DatabaseSync(path);
  db.exec('PRAGMA foreign_keys = ON; PRAGMA journal_mode = WAL;');
  db.exec(SCHEMA);
  return db;
}
