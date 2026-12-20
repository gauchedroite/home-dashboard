import assert from 'node:assert/strict';
import { test } from 'node:test';
import { handle } from './api.ts';
import { mkdtempSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { openDb } from './db.ts';

function setup() {
  const db = openDb(':memory:');
  db.exec(`
    INSERT INTO categories (id, name, sections) VALUES
      ('fruits', 'Fruits', '[{"title":"Portion","text":"1 fruit"}]'),
      ('poisson', 'Poisson', '[]');
    INSERT INTO meal_categories VALUES ('dejeuner', 'fruits', 1), ('diner-souper', 'poisson', 1);
    INSERT INTO shifts VALUES ('2026-12-19', 'night', '23:00', '07:00');
    INSERT INTO school_days VALUES ('2026-12-18', 'pedagogical');
  `);
  const call = (method: string, path: string, body: unknown = null) => {
    const url = new URL(path, 'http://x');
    return handle(db, method, url.pathname, url.searchParams, body) as { status: number; body: any };
  };
  return { db, call };
}

test('checking a box shows on dashboard, details and history', () => {
  const { call } = setup();
  assert.equal(call('PUT', '/intake/2026-12-19/dejeuner/fruits', { checked: true }).status, 204);
  assert.equal(call('PUT', '/intake/2026-12-19/dejeuner/fruits', { checked: true }).status, 204); // idempotent

  const dash = call('GET', '/dashboard?date=2026-12-19').body;
  assert.deepEqual(dash.meals.map((m: any) => m.id), ['dejeuner', 'diner-souper']);
  assert.deepEqual(dash.meals[0].categories, [{ id: 'fruits', name: 'Fruits', checked: true }]);
  assert.deepEqual(dash.meals[1].categories, [{ id: 'poisson', name: 'Poisson', checked: false }]);
  assert.deepEqual(dash.shift, { type: 'night', start: '23:00', end: '07:00' });

  const cat = call('GET', '/categories/fruits?date=2026-12-19').body;
  assert.deepEqual(cat.sections, [{ title: 'Portion', text: '1 fruit' }]);
  assert.equal(cat.last7.length, 7);
  assert.deepEqual(cat.last7.at(-1), { date: '2026-12-19', checked: true });
  assert.equal(cat.last7[0].checked, false);

  const hist = call('GET', '/history?to=2026-12-19&days=7').body;
  assert.equal(hist.dates.at(-1), '2026-12-19');
  assert.deepEqual(hist.meals[0].rows[0].checked, [false, false, false, false, false, false, true]);

  assert.equal(call('PUT', '/intake/2026-12-19/dejeuner/fruits', { checked: false }).status, 204);
  assert.equal(call('GET', '/dashboard?date=2026-12-19').body.meals[0].categories[0].checked, false);
});

test('a removed category disappears from the dashboard but stays in history', () => {
  const { db, call } = setup();
  call('PUT', '/intake/2026-12-18/diner-souper/poisson', { checked: true });
  db.exec(`UPDATE categories SET active = 0 WHERE id = 'poisson'`);

  assert.deepEqual(call('GET', '/dashboard?date=2026-12-19').body.meals[1].categories, []);
  const rows = call('GET', '/history?to=2026-12-19&days=2').body.meals[1].rows;
  assert.deepEqual(rows, [{ id: 'poisson', name: 'Poisson', checked: [true, false] }]);
  assert.equal(call('PUT', '/intake/2026-12-19/diner-souper/poisson', { checked: true }).status, 404);
});

test('an old database gets Dîner and Souper merged into Dîner/Souper', () => {
  const path = join(mkdtempSync(join(tmpdir(), 'hd-')), 'old.db');
  const old = new DatabaseSync(path);
  old.exec(`
    CREATE TABLE meals (id TEXT PRIMARY KEY, name TEXT NOT NULL, color TEXT NOT NULL, position INTEGER NOT NULL);
    CREATE TABLE categories (id TEXT PRIMARY KEY, name TEXT NOT NULL, sections TEXT NOT NULL DEFAULT '[]', active INTEGER NOT NULL DEFAULT 1);
    CREATE TABLE meal_categories (meal_id TEXT NOT NULL REFERENCES meals(id), category_id TEXT NOT NULL REFERENCES categories(id), position INTEGER NOT NULL, PRIMARY KEY (meal_id, category_id));
    CREATE TABLE intake (date TEXT NOT NULL, meal_id TEXT NOT NULL REFERENCES meals(id), category_id TEXT NOT NULL REFERENCES categories(id), PRIMARY KEY (date, meal_id, category_id));
    INSERT INTO meals VALUES ('dejeuner', 'Déjeuner', '#B45309', 1), ('diner', 'Dîner', '#0E6E63', 2), ('souper', 'Souper', '#4338CA', 3);
    INSERT INTO categories (id, name) VALUES ('a', 'A'), ('b', 'B'), ('c', 'C');
    INSERT INTO meal_categories VALUES ('diner', 'b', 1), ('diner', 'a', 2), ('souper', 'a', 1), ('souper', 'c', 2);
    INSERT INTO intake VALUES ('2026-12-18', 'diner', 'a'), ('2026-12-18', 'souper', 'a'), ('2026-12-19', 'souper', 'c');
  `);
  old.close();

  const db = openDb(path);
  openDb(path).close(); // a second open changes nothing
  const call = (p: string) => handle(db, 'GET', p.split('?')[0], new URL(p, 'http://x').searchParams, null) as { body: any };
  const dash = call('/dashboard?date=2026-12-19').body;
  assert.deepEqual(dash.meals.map((m: any) => [m.id, m.name, m.color]),
    [['dejeuner', 'Déjeuner', '#B45309'], ['diner-souper', 'Dîner/Souper', '#0E6E63']]);
  assert.deepEqual(dash.meals[1].categories.map((c: any) => [c.id, c.checked]), [['b', false], ['a', false], ['c', true]]);
  assert.deepEqual(db.prepare("SELECT date, category_id FROM intake ORDER BY date").all().map((r: any) => [r.date, r.category_id]),
    [['2026-12-18', 'a'], ['2026-12-19', 'c']]);
  db.close();
});

test('schedule fills in off days, school and weekends', () => {
  const { call } = setup();
  const days = call('GET', '/schedule?from=2026-12-18&days=3').body.days;
  assert.deepEqual(days.map((d: any) => d.school), ['pedagogical', 'weekend', 'weekend']);
  assert.equal(days[0].shift.type, 'off');
  assert.equal(days[1].shift.type, 'night');
});

test('bad input is rejected', () => {
  const { call } = setup();
  assert.equal(call('GET', '/dashboard?date=2026-02-30').status, 400);
  assert.equal(call('GET', '/history?days=0').status, 400);
  assert.equal(call('PUT', '/intake/2026-12-19/dejeuner/fruits', { checked: 'yes' }).status, 400);
  assert.equal(call('GET', '/categories/nope').status, 404);
  assert.equal(call('GET', '/nope').status, 404);
});
