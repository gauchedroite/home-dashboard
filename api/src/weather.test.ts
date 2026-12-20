import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { iconFor, parseCityPage } from './weather.ts';

// Real Environment Canada response for Gatineau, issued 2026-12-20 05:00 local.
const page = JSON.parse(readFileSync(new URL('./fixtures/ec-qc-126.json', import.meta.url), 'utf8'));

test('parses current conditions, today and the next days', () => {
  const w = parseCityPage(page, '2026-12-20');
  assert.deepEqual(w.now, { icon: 'snow', temp: -5, text: 'Neige faible' });
  assert.deepEqual(w.today, { min: -1, max: -1 });
  assert.deepEqual(w.forecast[0], { date: '2026-12-21', icon: 'sleet', min: -8, max: 1 });
  assert.deepEqual(w.forecast.map((d) => d.date), ['2026-12-21', '2026-12-22', '2026-12-23', '2026-12-24', '2026-12-25']);
});

test('after midnight, yesterday’s forecast still gives the right days', () => {
  const w = parseCityPage(page, '2026-12-21');
  assert.deepEqual(w.today, { min: -8, max: 1 });
  assert.equal(w.forecast[0].date, '2026-12-22');
});

test('missing data gives nulls, unknown icons show as cloudy', () => {
  assert.deepEqual(parseCityPage({}, '2026-12-20'), { now: null, today: { min: null, max: null }, forecast: [] });
  assert.equal(iconFor(99), 'cloudy');
  assert.equal(iconFor(30), 'clear');
});
