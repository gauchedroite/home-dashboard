// Sample data for development: `npm run seed`. Safe to run again (replaces the same rows).
import { openDb } from './db.ts';
import { addDays, today } from './dates.ts';
import { DB_PATH } from './config.ts';

const db = openDb(DB_PATH);

const short = (examples: string[], benefit: string) =>
  JSON.stringify([
    { title: 'Ce qui compte', items: examples },
    { title: 'Bienfaits pour la santé', items: [benefit] },
  ]);

const categories: [string, string, string][] = [
  ['fruits', 'Fruits', JSON.stringify([
    { title: 'Ce qui compte', items: ['Pommes', 'Petits fruits', 'Oranges', 'Bananes', 'Poires', 'Raisins', 'Kiwi', 'Melon'] },
    { title: 'Bienfaits pour la santé', items: [
      'Les fibres favorisent la digestion et la satiété.',
      'La vitamine C soutient le système immunitaire et l’absorption du fer.',
      'Le potassium aide à maintenir une tension artérielle saine.',
    ] },
    { title: 'Portion suggérée', text: '1 fruit moyen, ou ½ tasse de fruits coupés ou de petits fruits.' },
    { title: 'Conseil', text: 'Privilégiez le fruit entier plutôt que le jus, qui perd ses fibres.' },
  ])],
  ['grains-entiers', 'Grains entiers', short(['Gruau', 'Pain de blé entier', 'Riz brun', 'Quinoa'], 'Les fibres aident à stabiliser la glycémie.')],
  ['produits-laitiers', 'Produits laitiers', short(['Lait', 'Yogourt', 'Fromage'], 'Le calcium et la vitamine D soutiennent la santé des os.')],
  ['proteines', 'Protéines', short(['Œufs', 'Tofu', 'Beurre d’arachide'], 'Les protéines aident à maintenir la masse musculaire.')],
  ['noix-graines', 'Noix et graines', short(['Amandes', 'Noix de Grenoble', 'Graines de chia'], 'Bons gras insaturés pour la santé du cœur.')],
  ['legumes', 'Légumes', short(['Carottes', 'Brocoli', 'Poivrons', 'Tomates'], 'Riches en fibres, vitamines et minéraux.')],
  ['legumineuses', 'Légumineuses', short(['Lentilles', 'Pois chiches', 'Haricots noirs'], 'Protéines végétales et fibres.')],
  ['proteines-maigres', 'Protéines maigres', short(['Poulet', 'Dinde', 'Tofu'], 'Des protéines avec peu de gras saturés.')],
  ['poisson', 'Poisson', short(['Saumon', 'Truite', 'Sardines'], 'Les oméga-3 soutiennent la santé du cœur.')],
  ['legumes-verts', 'Légumes verts', short(['Épinards', 'Kale', 'Laitue romaine'], 'Folate, vitamine K et fer.')],
];

const meals: Record<string, string[]> = {
  dejeuner: ['fruits', 'grains-entiers', 'produits-laitiers', 'proteines', 'noix-graines'],
  diner: ['legumes', 'legumineuses', 'grains-entiers', 'proteines-maigres', 'fruits'],
  souper: ['legumes', 'poisson', 'grains-entiers', 'legumes-verts', 'produits-laitiers'],
};

const upsertCategory = db.prepare('INSERT OR REPLACE INTO categories (id, name, sections, active) VALUES (?, ?, ?, 1)');
for (const [id, name, sections] of categories) upsertCategory.run(id, name, sections);

const upsertMealCategory = db.prepare('INSERT OR REPLACE INTO meal_categories (meal_id, category_id, position) VALUES (?, ?, ?)');
for (const [mealId, ids] of Object.entries(meals)) ids.forEach((id, i) => upsertMealCategory.run(mealId, id, i + 1));

// Two weeks of shifts around today, a pedagogical day and some past intake.
const t = today();
const pattern = ['day', 'day', 'off', 'off', 'night', 'night', 'night', 'off', 'off', 'day', 'day', 'vacation', 'vacation', 'vacation'];
const hours: Record<string, [string | null, string | null]> = {
  day: ['07:00', '19:00'], night: ['19:00', '07:00'], vacation: [null, null], off: [null, null],
};
const upsertShift = db.prepare('INSERT OR REPLACE INTO shifts (date, type, start_time, end_time) VALUES (?, ?, ?, ?)');
pattern.forEach((type, i) => upsertShift.run(addDays(t, i - 5), type, ...hours[type]));

db.prepare('INSERT OR REPLACE INTO school_days (date, status) VALUES (?, ?)').run(addDays(t, 3), 'pedagogical');

const logIntake = db.prepare('INSERT OR IGNORE INTO intake (date, meal_id, category_id) VALUES (?, ?, ?)');
for (let d = 1; d <= 6; d++) {
  for (const [mealId, ids] of Object.entries(meals)) {
    ids.forEach((id, i) => { if ((i + d) % 3 !== 0) logIntake.run(addDays(t, -d), mealId, id); });
  }
}

console.log(`Seeded ${DB_PATH}`);
