import assert from 'node:assert/strict';
import { test } from 'node:test';
import { handleAdmin, sectionsToText, textToSections } from './admin.ts';
import { handle } from './api.ts';
import { openDb } from './db.ts';

function setup() {
  const db = openDb(':memory:');
  const admin = (method: string, path: string, form: Record<string, string | string[]> = {}) => {
    const f = new URLSearchParams();
    for (const [k, v] of Object.entries(form)) for (const x of [v].flat()) f.append(k, x);
    const url = new URL(path, 'http://x');
    return handleAdmin(db, method, url.pathname, url.searchParams, f);
  };
  const api = (path: string) => {
    const url = new URL(path, 'http://x');
    return handle(db, 'GET', url.pathname, url.searchParams, null).body as any;
  };
  return { db, admin, api };
}

test('sections round-trip between text and JSON', () => {
  const text = '## Ce qui compte\n- Pommes\n- Poires\n\n## Portion\n1 fruit moyen,\nou ½ tasse.';
  const sections = textToSections(text);
  assert.deepEqual(sections, [
    { title: 'Ce qui compte', items: ['Pommes', 'Poires'] },
    { title: 'Portion', text: '1 fruit moyen, ou ½ tasse.' },
  ]);
  assert.deepEqual(textToSections(sectionsToText(sections)), sections);
  assert.throws(() => textToSections('- sans titre'), /commencer par un titre/);
  assert.throws(() => textToSections('## Mixte\n- a\ntexte'), /pas les deux/);
  assert.throws(() => textToSections('## Vide'), /vide/);
});

test('a food created in admin shows on the dashboard and its details page', () => {
  const { admin, api } = setup();
  const created = admin('POST', '/admin/foods', { name: 'Légumes verts' });
  assert.deepEqual(created, { status: 303, location: '/admin/foods/legumes-verts' });

  assert.equal(admin('POST', '/admin/foods/legumes-verts', {
    name: 'Légumes verts', meal: ['diner', 'souper'], sections: '## Exemples\n- Épinards\n- Kale',
  }).status, 303);
  assert.deepEqual(api('/dashboard').meals[1].categories, [{ id: 'legumes-verts', name: 'Légumes verts', checked: false }]);
  assert.deepEqual(api('/categories/legumes-verts').sections, [{ title: 'Exemples', items: ['Épinards', 'Kale'] }]);

  // Same name again gets its own id.
  assert.equal(admin('POST', '/admin/foods', { name: 'Légumes verts' }).location, '/admin/foods/legumes-verts-2');

  // Invalid sections: nothing saved, the page comes back with the error and the typed text.
  const bad = admin('POST', '/admin/foods/legumes-verts', { name: 'X', sections: 'oups' });
  assert.equal(bad.status, 400);
  assert.match(bad.html!, /commencer par un titre/);
  assert.match(bad.html!, /oups/);
  assert.equal(api('/categories/legumes-verts').name, 'Légumes verts');

  // Deactivate: gone from the dashboard.
  admin('POST', '/admin/foods/legumes-verts/active', { active: '0' });
  assert.deepEqual(api('/dashboard').meals[1].categories, []);
});

test('meal order can be changed and items removed', () => {
  const { admin, api } = setup();
  for (const name of ['A', 'B', 'C']) admin('POST', '/admin/foods', { name });
  for (const id of ['a', 'b', 'c']) admin('POST', '/admin/meals/dejeuner/add', { category: id });
  admin('POST', '/admin/meals/dejeuner/move', { category: 'c', dir: 'up' });
  admin('POST', '/admin/meals/dejeuner/remove', { category: 'a' });
  assert.deepEqual(api('/dashboard').meals[0].categories.map((c: any) => c.id), ['c', 'b']);
});

test('schedule form saves shifts with default hours and school exceptions', () => {
  const { admin, api } = setup();
  const r = admin('POST', '/admin/schedule', {
    from: '2026-12-14',
    'type_2026-12-14': 'day', 'start_2026-12-14': '', 'end_2026-12-14': '',
    'type_2026-12-15': 'night', 'start_2026-12-15': '20:00', 'end_2026-12-15': '08:00',
    'type_2026-12-16': 'vacation', 'school_2026-12-16': 'pedagogical',
    'type_2026-12-17': 'off', 'school_2026-12-17': '',
  });
  assert.deepEqual(r, { status: 303, location: '/admin/schedule?from=2026-12-14' });
  const days = api('/schedule?from=2026-12-14&days=4').days;
  assert.deepEqual(days.map((d: any) => d.shift), [
    { type: 'day', start: '07:00', end: '15:00' },
    { type: 'night', start: '20:00', end: '08:00' },
    { type: 'vacation', start: null, end: null },
    { type: 'off', start: null, end: null },
  ]);
  assert.deepEqual(days.map((d: any) => d.school), ['school', 'school', 'pedagogical', 'school']);

  // Back to off and automatic.
  admin('POST', '/admin/schedule', { 'type_2026-12-16': 'off', 'school_2026-12-16': '' });
  assert.deepEqual(api('/schedule?from=2026-12-16&days=1').days[0], {
    date: '2026-12-16', shift: { type: 'off', start: null, end: null }, school: 'school',
  });
});

test('pages render and escape what was typed', () => {
  const { admin } = setup();
  admin('POST', '/admin/foods', { name: '<b>x</b>' });
  const html = admin('GET', '/admin/foods').html!;
  assert.match(html, /&lt;b&gt;x&lt;\/b&gt;/);
  assert.doesNotMatch(html, /<b>x<\/b>/);
  assert.equal(admin('GET', '/admin/schedule?from=2026-12-16').status, 200);
  assert.match(admin('GET', '/admin/schedule?from=2026-12-16').html!, /name="type_2026-12-14"/); // starts on Monday
  assert.equal(admin('GET', '/admin/nope').status, 404);
});
