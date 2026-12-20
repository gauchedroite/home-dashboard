import assert from 'node:assert/strict';
import { test } from 'node:test';
import { handle } from './api.ts';
import { openDb } from './db.ts';

function setup() {
  const db = openDb(':memory:');
  db.exec(`
    INSERT INTO categories (id, name, sections) VALUES
      ('fruits', 'Fruits', '[{"title":"Portion","text":"1 fruit"}]'),
      ('poisson', 'Poisson', '[]');
    INSERT INTO meal_categories VALUES ('dejeuner', 'fruits', 1), ('souper', 'poisson', 1);
    INSERT INTO shifts VALUES ('2026-12-19', 'night', '19:00', '07:00');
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
  assert.deepEqual(dash.meals.map((m: any) => m.id), ['dejeuner', 'diner', 'souper']);
  assert.deepEqual(dash.meals[0].categories, [{ id: 'fruits', name: 'Fruits', checked: true }]);
  assert.deepEqual(dash.meals[1].categories, []);
  assert.deepEqual(dash.shift, { type: 'night', start: '19:00', end: '07:00' });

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
  call('PUT', '/intake/2026-12-18/souper/poisson', { checked: true });
  db.exec(`UPDATE categories SET active = 0 WHERE id = 'poisson'`);

  assert.deepEqual(call('GET', '/dashboard?date=2026-12-19').body.meals[2].categories, []);
  const rows = call('GET', '/history?to=2026-12-19&days=2').body.meals[2].rows;
  assert.deepEqual(rows, [{ id: 'poisson', name: 'Poisson', checked: [true, false] }]);
  assert.equal(call('PUT', '/intake/2026-12-19/souper/poisson', { checked: true }).status, 404);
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
