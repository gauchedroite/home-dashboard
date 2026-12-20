// The device endpoints from api/README.md, as one function of (method, path, query, body).
// No HTTP in here, so tests call it directly.
import type { DatabaseSync } from 'node:sqlite';
import { addDays, isDate, isWeekend, range, today } from './dates.ts';
import { currentWeather } from './weather.ts';

/** `body` is sent as JSON, `html` as a page, `location` as a redirect. */
export type Reply = { status: number; body?: unknown; html?: string; location?: string };

class HttpError extends Error {
  status: number;
  constructor(status: number, message: string) {
    super(message);
    this.status = status;
  }
}

type Row = Record<string, unknown>;

function dateParam(value: string | null, fallback: string): string {
  const v = value ?? fallback;
  if (!isDate(v)) throw new HttpError(400, `invalid date: ${v}`);
  return v;
}

function daysParam(value: string | null, fallback: number): number {
  const n = value === null ? fallback : Number(value);
  if (!Number.isInteger(n) || n < 1 || n > 62) throw new HttpError(400, 'days must be 1–62');
  return n;
}

function shiftFor(db: DatabaseSync, date: string) {
  const row = db.prepare('SELECT type, start_time, end_time FROM shifts WHERE date = ?').get(date) as Row | undefined;
  return row
    ? { type: row.type, start: row.start_time ?? null, end: row.end_time ?? null }
    : { type: 'off', start: null, end: null };
}

function dashboard(db: DatabaseSync, q: URLSearchParams) {
  const date = dateParam(q.get('date'), today());
  const categories = db.prepare(`
    SELECT c.id, c.name,
           EXISTS (SELECT 1 FROM intake i WHERE i.date = ? AND i.meal_id = mc.meal_id AND i.category_id = c.id) AS checked
    FROM meal_categories mc JOIN categories c ON c.id = mc.category_id
    WHERE mc.meal_id = ? AND c.active = 1
    ORDER BY mc.position`);
  const meals = (db.prepare('SELECT id, name, color FROM meals ORDER BY position').all() as Row[]).map((m) => ({
    ...m,
    categories: (categories.all(date, m.id as string) as Row[]).map((c) => ({ ...c, checked: c.checked === 1 })),
  }));
  // Weather only for today: past days have no forecast to show.
  const weather = date === today() ? currentWeather(date) : null;
  return { date, weather, shift: shiftFor(db, date), meals };
}

function putIntake(db: DatabaseSync, date: string, mealId: string, categoryId: string, body: unknown): Reply {
  if (!isDate(date)) throw new HttpError(400, `invalid date: ${date}`);
  const checked = (body as { checked?: unknown } | null)?.checked;
  if (typeof checked !== 'boolean') throw new HttpError(400, 'body must be { "checked": true | false }');
  const offered = db.prepare(`
    SELECT 1 FROM meal_categories mc JOIN categories c ON c.id = mc.category_id
    WHERE mc.meal_id = ? AND mc.category_id = ? AND c.active = 1`).get(mealId, categoryId);
  if (!offered) throw new HttpError(404, `no category ${categoryId} in meal ${mealId}`);
  if (checked) {
    db.prepare('INSERT OR IGNORE INTO intake (date, meal_id, category_id) VALUES (?, ?, ?)').run(date, mealId, categoryId);
  } else {
    db.prepare('DELETE FROM intake WHERE date = ? AND meal_id = ? AND category_id = ?').run(date, mealId, categoryId);
  }
  return { status: 204 };
}

function category(db: DatabaseSync, id: string, q: URLSearchParams) {
  const date = dateParam(q.get('date'), today());
  const row = db.prepare('SELECT id, name, sections FROM categories WHERE id = ?').get(id) as Row | undefined;
  if (!row) throw new HttpError(404, `no category ${id}`);
  const from = addDays(date, -6);
  const logged = new Set(
    (db.prepare('SELECT DISTINCT date FROM intake WHERE category_id = ? AND date BETWEEN ? AND ?').all(id, from, date) as Row[])
      .map((r) => r.date),
  );
  return {
    id: row.id,
    name: row.name,
    sections: JSON.parse(row.sections as string),
    last7: range(from, 7).map((d) => ({ date: d, checked: logged.has(d) })),
  };
}

function schedule(db: DatabaseSync, q: URLSearchParams) {
  const from = dateParam(q.get('from'), today());
  const school = db.prepare('SELECT status FROM school_days WHERE date = ?');
  return {
    days: range(from, daysParam(q.get('days'), 14)).map((date) => ({
      date,
      shift: shiftFor(db, date),
      school: (school.get(date) as Row | undefined)?.status ?? (isWeekend(date) ? 'weekend' : 'school'),
    })),
  };
}

function history(db: DatabaseSync, q: URLSearchParams) {
  const to = dateParam(q.get('to'), today());
  const days = daysParam(q.get('days'), 7);
  const from = addDays(to, -(days - 1));
  const dates = range(from, days);

  const offered = db.prepare(`
    SELECT c.id, c.name FROM meal_categories mc JOIN categories c ON c.id = mc.category_id
    WHERE mc.meal_id = ? AND c.active = 1 ORDER BY mc.position`);
  const logged = db.prepare(`
    SELECT i.date, c.id, c.name FROM intake i JOIN categories c ON c.id = i.category_id
    WHERE i.meal_id = ? AND i.date BETWEEN ? AND ? ORDER BY c.name`);

  const meals = (db.prepare('SELECT id, name, color FROM meals ORDER BY position').all() as Row[]).map((m) => {
    // Offered categories first, in display order; then any no longer offered but logged in the range.
    const rows = new Map<string, { id: string; name: string; checked: boolean[] }>();
    for (const c of offered.all(m.id as string) as Row[]) {
      rows.set(c.id as string, { id: c.id as string, name: c.name as string, checked: dates.map(() => false) });
    }
    for (const r of logged.all(m.id as string, from, to) as Row[]) {
      const id = r.id as string;
      if (!rows.has(id)) rows.set(id, { id, name: r.name as string, checked: dates.map(() => false) });
      rows.get(id)!.checked[dates.indexOf(r.date as string)] = true;
    }
    return { ...m, rows: [...rows.values()] };
  });
  return { dates, meals };
}

export function handle(db: DatabaseSync, method: string, path: string, query: URLSearchParams, body: unknown): Reply {
  try {
    const parts = path.split('/').filter(Boolean).map(decodeURIComponent);
    if (method === 'GET' && path === '/dashboard') return { status: 200, body: dashboard(db, query) };
    if (method === 'GET' && path === '/schedule') return { status: 200, body: schedule(db, query) };
    if (method === 'GET' && path === '/history') return { status: 200, body: history(db, query) };
    if (method === 'GET' && parts[0] === 'categories' && parts.length === 2) return { status: 200, body: category(db, parts[1], query) };
    if (method === 'PUT' && parts[0] === 'intake' && parts.length === 4) return putIntake(db, parts[1], parts[2], parts[3], body);
    return { status: 404, body: { error: 'not found' } };
  } catch (e) {
    if (e instanceof HttpError) return { status: e.status, body: { error: e.message } };
    throw e;
  }
}
