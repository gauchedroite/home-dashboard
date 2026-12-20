// Admin web page (/admin), used from the laptop: plain HTML forms, no JavaScript.
// Every POST redirects back (303), so reloading a page never resubmits a form.
import type { DatabaseSync } from 'node:sqlite';
import type { Reply } from './api.ts';
import { addDays, isDate, isWeekend, parse, range, today } from './dates.ts';

type Row = Record<string, unknown>;
type Section = { title: string; items?: string[]; text?: string };

const SHIFTS: [string, string][] = [['off', 'Congé'], ['day', 'Jour'], ['night', 'Nuit'], ['vacation', 'Vacances']];
const SCHOOL: [string, string][] = [
  ['', 'Auto (école / fin de semaine)'], ['pedagogical', 'Journée pédagogique'], ['holiday', 'Congé scolaire'],
  ['school', 'École'], ['weekend', 'Fin de semaine'],
];
const DEFAULT_HOURS: Record<string, [string, string]> = { day: ['07:00', '15:00'], night: ['23:00', '07:00'] };
const WEEKS = 4;
// How many foods the tablet shows per meal. Accueil has 3 columns of 7 rows; with 2
// meals, the second spans 2 columns (14 rows). Same rule as the firmware's
// dash_card_columns() and DASH_ROWS_PER_COLUMN.
function maxPerMeal(index: number, count: number): number {
  return count === 2 && index === 1 ? 14 : 7;
}

const esc = (v: unknown) =>
  String(v ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]!);
const page = (title: string, body: string, status = 200): Reply => ({ status, html: layout(title, body) });
const redirect = (location: string): Reply => ({ status: 303, location });
const options = (list: [string, string][], selected: unknown) =>
  list.map(([v, label]) => `<option value="${esc(v)}"${v === selected ? ' selected' : ''}>${esc(label)}</option>`).join('');

function layout(title: string, body: string): string {
  return `<!doctype html>
<html lang="fr-CA"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)} · Admin</title>
<style>
body{font:16px/1.45 system-ui,sans-serif;margin:0;color:#1C1F23;background:#F3F1EC}
nav{background:#1C1F23;padding:12px 24px;display:flex;gap:20px}nav a{color:#fff;font-weight:600;text-decoration:none}
main{max-width:980px;margin:0 auto;padding:24px}h1{margin:0 0 16px}h2{margin:28px 0 8px}
.card{background:#fff;border:2px solid #E2DED5;border-radius:12px;padding:16px 20px;margin-bottom:16px}
table{border-collapse:collapse;width:100%}td,th{padding:6px 8px;border-bottom:1px solid #EEEBE4;text-align:left}
tr.we td{background:#F8F6F1}input,select,textarea,button{font:inherit}button{cursor:pointer}
textarea{width:100%;box-sizing:border-box;font-family:ui-monospace,monospace}
.inline{display:inline}.muted{color:#5B616B}.warn{color:#9A3412;font-weight:600}.error{background:#FEE2E2;border-color:#FCA5A5}
ol li{padding:4px 0}
*,*::before,*::after{box-sizing:border-box}input,select,textarea{max-width:100%}
.lbl{display:none}.hours{white-space:nowrap}.foods{list-style:none;padding-left:0;counter-reset:n}.foods li{display:flex;flex-wrap:wrap;align-items:center;gap:6px}.foods li::before{counter-increment:n;content:counter(n) ".";min-width:1.4em;color:#5B616B}.foods li a{margin-right:6px}
/* Phones: stacked schedule days, bigger tap targets. */
@media (max-width:640px){
main{padding:16px 12px}.card{padding:12px 14px}h2{margin-top:20px}nav{padding:0 12px;gap:4px}nav a{padding:14px 10px}
input,select,button{min-height:44px;font-size:16px}input[type=checkbox]{min-height:0;width:22px;height:22px}
.sched thead{display:none}.sched,.sched tbody{display:block}
.sched tr.we{background:#F8F6F1}.sched tr.we td{background:none}.sched tr{display:grid;grid-template-columns:1fr 1fr;gap:8px 12px;padding:12px 4px;border-bottom:1px solid #E2DED5}
.sched td{display:block;padding:0;border:0}.sched td:first-child{grid-column:1/-1;font-weight:600}
.sched td.hours{grid-column:1/-1;order:3}.sched select{width:100%}.sched .hours input{width:calc(50% - 14px)}
.lbl{display:block;font-size:13px;color:#5B616B;margin-bottom:2px}
.foods li{padding:8px 0;border-bottom:1px solid #EEEBE4}.foods li a{margin-right:auto}ul li{padding:6px 0}.foods button{min-width:44px}
.new{display:flex;flex-wrap:wrap;gap:8px}.new input{flex:1 1 180px}
}
</style></head>
<body><nav><a href="/admin/schedule">Horaire</a><a href="/admin/foods">Aliments</a></nav>
<main><h1>${esc(title)}</h1>${body}</main></body></html>`;
}

function dayLabel(date: string): string {
  return parse(date).toLocaleDateString('fr-CA', { weekday: 'short', day: 'numeric', month: 'short' });
}

// Weeks start on Sunday, like the family's paper calendars.
function sundayOf(date: string): string {
  return addDays(date, -parse(date).getDay());
}

// ---- Schedule: the daughter's shifts and the grand-daughter's school days ----

function schedulePage(db: DatabaseSync, q: URLSearchParams): Reply {
  const from = sundayOf(isDate(q.get('from') ?? '') ? q.get('from')! : today());
  const shift = db.prepare('SELECT type, start_time, end_time FROM shifts WHERE date = ?');
  const school = db.prepare('SELECT status FROM school_days WHERE date = ?');
  const rows = range(from, WEEKS * 7).map((d) => {
    const s = (shift.get(d) as Row | undefined) ?? { type: 'off' };
    const sc = (school.get(d) as Row | undefined)?.status ?? '';
    return `<tr${isWeekend(d) ? ' class="we"' : ''}${d === today() ? ' style="font-weight:700"' : ''}>
<td>${esc(dayLabel(d))}</td>
<td><span class="lbl" aria-hidden="true">Quart</span><select name="type_${d}" aria-label="Quart, ${esc(dayLabel(d))}">${options(SHIFTS, s.type)}</select></td>
<td class="hours"><span class="lbl" aria-hidden="true">Heures</span><input type="time" name="start_${d}" value="${esc(s.start_time)}" aria-label="Début"> – <input type="time" name="end_${d}" value="${esc(s.end_time)}" aria-label="Fin"></td>
<td><span class="lbl" aria-hidden="true">École</span><select name="school_${d}" aria-label="École, ${esc(dayLabel(d))}">${options(SCHOOL, sc)}</select></td></tr>`;
  }).join('');
  return page('Horaire', `
<p><a href="/admin/schedule?from=${addDays(from, -WEEKS * 7)}">← ${WEEKS} semaines plus tôt</a> ·
<a href="/admin/schedule">Cette semaine</a> ·
<a href="/admin/schedule?from=${addDays(from, WEEKS * 7)}">${WEEKS} semaines plus tard →</a></p>
<form method="post" action="/admin/schedule" class="card">
<input type="hidden" name="from" value="${from}">
<p class="muted">Heures vides : 7 h – 15 h pour un quart de jour, 23 h – 7 h pour un quart de nuit.</p>
<table class="sched"><thead><tr><th>Jour</th><th>Quart</th><th>Heures</th><th>École</th></tr></thead><tbody>${rows}</tbody></table>
<p><button type="submit">Enregistrer</button></p></form>`);
}

function saveSchedule(db: DatabaseSync, f: URLSearchParams): Reply {
  const time = (v: string | null) => (v && /^\d{2}:\d{2}$/.test(v) ? v : null);
  const upsertShift = db.prepare('INSERT OR REPLACE INTO shifts (date, type, start_time, end_time) VALUES (?, ?, ?, ?)');
  const deleteShift = db.prepare('DELETE FROM shifts WHERE date = ?');
  const upsertSchool = db.prepare('INSERT OR REPLACE INTO school_days (date, status) VALUES (?, ?)');
  const deleteSchool = db.prepare('DELETE FROM school_days WHERE date = ?');
  for (const [key, type] of f) {
    if (!key.startsWith('type_')) continue;
    const d = key.slice(5);
    if (!isDate(d) || !SHIFTS.some(([v]) => v === type)) return page('Horaire', `<p class="card error">Valeur invalide pour ${esc(d)}.</p>`, 400);
    if (type === 'off') {
      deleteShift.run(d); // no row = off
    } else {
      const [ds, de] = DEFAULT_HOURS[type] ?? [null, null];
      const timed = type === 'day' || type === 'night';
      upsertShift.run(d, type, timed ? time(f.get(`start_${d}`)) ?? ds : null, timed ? time(f.get(`end_${d}`)) ?? de : null);
    }
    const sc = f.get(`school_${d}`) ?? '';
    if (sc === '') deleteSchool.run(d); // no row = automatic
    else if (SCHOOL.some(([v]) => v === sc)) upsertSchool.run(d, sc);
  }
  const from = f.get('from');
  return redirect(`/admin/schedule${from && isDate(from) ? `?from=${from}` : ''}`);
}

// ---- Food categories and the meals that offer them ----

/** Sections as editable text: "## Title", then "- item" lines or a paragraph. */
export function sectionsToText(sections: Section[]): string {
  return sections.map((s) => `## ${s.title}\n${s.items ? s.items.map((i) => `- ${i}`).join('\n') : s.text ?? ''}`).join('\n\n');
}

export function textToSections(text: string): Section[] {
  const out: { title: string; items: string[]; lines: string[] }[] = [];
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim();
    if (!line) continue;
    if (line.startsWith('## ')) { out.push({ title: line.slice(3).trim(), items: [], lines: [] }); continue; }
    const cur = out.at(-1);
    if (!cur) throw new Error('Le texte doit commencer par un titre de section (« ## Titre »).');
    if (line.startsWith('- ')) cur.items.push(line.slice(2).trim());
    else cur.lines.push(line);
  }
  return out.map(({ title, items, lines }) => {
    if (!title) throw new Error('Une section n’a pas de titre.');
    if (items.length && lines.length) throw new Error(`Section « ${title} » : une liste (« - ») ou un paragraphe, pas les deux.`);
    if (!items.length && !lines.length) throw new Error(`Section « ${title} » est vide.`);
    return items.length ? { title, items } : { title, text: lines.join(' ') };
  });
}

function slug(name: string): string {
  return name.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'aliment';
}

function mealCategories(db: DatabaseSync, mealId: string): Row[] {
  return db.prepare(`
    SELECT c.id, c.name FROM meal_categories mc JOIN categories c ON c.id = mc.category_id
    WHERE mc.meal_id = ? AND c.active = 1 ORDER BY mc.position`).all(mealId) as Row[];
}

function foodsPage(db: DatabaseSync): Reply {
  const meals = db.prepare('SELECT id, name FROM meals ORDER BY position').all() as Row[];
  const active = db.prepare('SELECT id, name FROM categories WHERE active = 1 ORDER BY name').all() as Row[];
  const inactive = db.prepare('SELECT id, name FROM categories WHERE active = 0 ORDER BY name').all() as Row[];
  const button = (meal: unknown, action: string, cat: unknown, label: string, extra = '') =>
    `<form method="post" action="/admin/meals/${esc(meal)}/${action}" class="inline"><input type="hidden" name="category" value="${esc(cat)}">${extra}<button type="submit">${label}</button></form>`;

  const mealCards = meals.map((m, index) => {
    const max = maxPerMeal(index, meals.length);
    const cats = mealCategories(db, m.id as string);
    const offered = new Set(cats.map((c) => c.id));
    const addable = active.filter((c) => !offered.has(c.id));
    const items = cats.map((c, i) => `<li${i >= max ? ' class="muted"' : ''}><a href="/admin/foods/${esc(c.id)}">${esc(c.name)}</a>
 ${button(m.id, 'move', c.id, '↑', '<input type="hidden" name="dir" value="up">')}
 ${button(m.id, 'move', c.id, '↓', '<input type="hidden" name="dir" value="down">')}
 ${button(m.id, 'remove', c.id, 'Retirer')}</li>`).join('');
    return `<div class="card"><h2 style="margin-top:0">${esc(m.name)}</h2>
${cats.length ? `<ol class="foods">${items}</ol>` : '<p class="muted">Aucun aliment.</p>'}
${cats.length > max ? `<p class="warn">Seuls les ${max} premiers s’affichent sur la tablette.</p>` : ''}
${addable.length ? `<form method="post" action="/admin/meals/${esc(m.id)}/add"><select name="category" aria-label="Aliment à ajouter">${options(addable.map((c) => [String(c.id), String(c.name)]), null)}</select> <button type="submit">Ajouter</button></form>` : ''}
</div>`;
  }).join('');

  return page('Aliments', `${mealCards}
<div class="card"><h2 style="margin-top:0">Tous les aliments</h2>
<ul>${active.map((c) => `<li><a href="/admin/foods/${esc(c.id)}">${esc(c.name)}</a></li>`).join('')}</ul>
<form method="post" action="/admin/foods" class="new"><label for="new-food">Nouvel aliment</label> <input id="new-food" name="name" required> <button type="submit">Créer</button></form>
${inactive.length ? `<h2>Désactivés</h2><p class="muted">Ils restent dans l’historique.</p><ul>${inactive.map((c) => `<li><a href="/admin/foods/${esc(c.id)}">${esc(c.name)}</a></li>`).join('')}</ul>` : ''}
</div>`);
}

function createFood(db: DatabaseSync, f: URLSearchParams): Reply {
  const name = (f.get('name') ?? '').trim();
  if (!name) return redirect('/admin/foods');
  const base = slug(name);
  let id = base;
  for (let n = 2; db.prepare('SELECT 1 FROM categories WHERE id = ?').get(id); n++) id = `${base}-${n}`;
  db.prepare('INSERT INTO categories (id, name) VALUES (?, ?)').run(id, name);
  return redirect(`/admin/foods/${id}`);
}

function foodPage(db: DatabaseSync, id: string, error?: string, draft?: { name: string; text: string; meals: string[] }): Reply {
  const cat = db.prepare('SELECT id, name, sections, active FROM categories WHERE id = ?').get(id) as Row | undefined;
  if (!cat) return page('Introuvable', '<p class="card">Cet aliment n’existe pas.</p>', 404);
  const meals = db.prepare('SELECT id, name FROM meals ORDER BY position').all() as Row[];
  const inMeal = new Set(draft?.meals ??
    (db.prepare('SELECT meal_id FROM meal_categories WHERE category_id = ?').all(id) as Row[]).map((r) => r.meal_id));
  const text = draft?.text ?? sectionsToText(JSON.parse(cat.sections as string));
  const active = cat.active === 1;
  return page(String(draft?.name || cat.name), `
${error ? `<p class="card error">${esc(error)}</p>` : ''}
${active ? '' : '<p class="card warn">Désactivé : n’apparaît plus sur la tablette, sauf dans l’historique.</p>'}
<form method="post" action="/admin/foods/${esc(id)}" class="card">
<p><label>Nom<br><input name="name" value="${esc(draft?.name ?? cat.name)}" required size="40" style="width:100%;max-width:28em"></label></p>
<p>Repas : ${meals.map((m) => `<label><input type="checkbox" name="meal" value="${esc(m.id)}"${inMeal.has(m.id) ? ' checked' : ''}> ${esc(m.name)}</label>`).join(' ')}</p>
<p><label for="sections">Détails</label><br>
<span class="muted">Chaque section commence par « ## Titre ». Ensuite, des lignes « - élément » pour une liste, ou du texte pour un paragraphe.</span>
<textarea id="sections" name="sections" rows="18">${esc(text)}</textarea></p>
<p><button type="submit">Enregistrer</button> <a href="/admin/foods">Retour</a></p></form>
<form method="post" action="/admin/foods/${esc(id)}/active" class="card">
<input type="hidden" name="active" value="${active ? 0 : 1}">
<button type="submit">${active ? 'Désactiver cet aliment' : 'Réactiver cet aliment'}</button>
<span class="muted">${active ? 'Il disparaît de la tablette mais reste dans l’historique.' : ''}</span></form>`, error ? 400 : 200);
}

function saveFood(db: DatabaseSync, id: string, f: URLSearchParams): Reply {
  if (!db.prepare('SELECT 1 FROM categories WHERE id = ?').get(id)) return foodPage(db, id);
  const name = (f.get('name') ?? '').trim();
  const text = f.get('sections') ?? '';
  const wanted = f.getAll('meal');
  let sections: Section[];
  try {
    if (!name) throw new Error('Le nom est obligatoire.');
    sections = textToSections(text);
  } catch (e) {
    return foodPage(db, id, (e as Error).message, { name, text, meals: wanted });
  }
  db.prepare('UPDATE categories SET name = ?, sections = ? WHERE id = ?').run(name, JSON.stringify(sections), id);
  for (const m of db.prepare('SELECT id FROM meals').all() as Row[]) {
    const mealId = m.id as string;
    if (wanted.includes(mealId)) addToMeal(db, mealId, id);
    else db.prepare('DELETE FROM meal_categories WHERE meal_id = ? AND category_id = ?').run(mealId, id);
  }
  return redirect(`/admin/foods/${id}`);
}

function addToMeal(db: DatabaseSync, mealId: string, categoryId: string): void {
  db.prepare(`
    INSERT OR IGNORE INTO meal_categories (meal_id, category_id, position)
    SELECT ?, ?, COALESCE(MAX(position), 0) + 1 FROM meal_categories WHERE meal_id = ?`).run(mealId, categoryId, mealId);
}

function moveInMeal(db: DatabaseSync, mealId: string, categoryId: string, dir: string): void {
  // Only the visible (active) ones, so ↑ ↓ never swap with a hidden category.
  const ids = mealCategories(db, mealId).map((r) => r.id as string);
  const i = ids.indexOf(categoryId);
  const j = dir === 'up' ? i - 1 : i + 1;
  if (i < 0 || j < 0 || j >= ids.length) return;
  [ids[i], ids[j]] = [ids[j], ids[i]];
  const set = db.prepare('UPDATE meal_categories SET position = ? WHERE meal_id = ? AND category_id = ?');
  ids.forEach((id, n) => set.run(n + 1, mealId, id));
}

export function handleAdmin(db: DatabaseSync, method: string, path: string, query: URLSearchParams, form: URLSearchParams): Reply {
  const p = path.split('/').filter(Boolean).map(decodeURIComponent); // ['admin', ...]
  const get = method === 'GET';
  const post = method === 'POST';

  if (get && p.length === 1) return redirect('/admin/schedule');
  if (p[1] === 'schedule' && p.length === 2) {
    if (get) return schedulePage(db, query);
    if (post) return saveSchedule(db, form);
  }
  if (p[1] === 'foods') {
    if (p.length === 2 && get) return foodsPage(db);
    if (p.length === 2 && post) return createFood(db, form);
    if (p.length === 3 && get) return foodPage(db, p[2]);
    if (p.length === 3 && post) return saveFood(db, p[2], form);
    if (p.length === 4 && p[3] === 'active' && post) {
      db.prepare('UPDATE categories SET active = ? WHERE id = ?').run(form.get('active') === '1' ? 1 : 0, p[2]);
      return redirect(`/admin/foods/${p[2]}`);
    }
  }
  if (p[1] === 'meals' && p.length === 4 && post) {
    const [, , mealId, action] = p;
    const categoryId = form.get('category') ?? '';
    const exists = db.prepare('SELECT 1 FROM meals WHERE id = ?').get(mealId)
      && db.prepare('SELECT 1 FROM categories WHERE id = ?').get(categoryId);
    if (exists) {
      if (action === 'add') addToMeal(db, mealId, categoryId);
      if (action === 'remove') db.prepare('DELETE FROM meal_categories WHERE meal_id = ? AND category_id = ?').run(mealId, categoryId);
      if (action === 'move') moveInMeal(db, mealId, categoryId, form.get('dir') ?? '');
    }
    return redirect('/admin/foods');
  }
  return page('Introuvable', '<p class="card">Cette page n’existe pas.</p>', 404);
}
