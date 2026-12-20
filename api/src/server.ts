import { createServer } from 'node:http';
import { handle } from './api.ts';
import { DB_PATH, EC_CITY, PORT, WEATHER_MINUTES } from './config.ts';
import { openDb } from './db.ts';
import { startWeather } from './weather.ts';

const db = openDb(DB_PATH);
startWeather(EC_CITY, WEATHER_MINUTES);
const MAX_BODY = 10_000;

createServer(async (req, res) => {
  const url = new URL(req.url ?? '/', 'http://localhost');
  let body: unknown = null;
  try {
    let raw = '';
    for await (const chunk of req) {
      raw += chunk;
      if (raw.length > MAX_BODY) throw new Error('body too large');
    }
    if (raw) body = JSON.parse(raw);
  } catch {
    res.writeHead(400, { 'Content-Type': 'application/json' }).end('{"error":"invalid body"}');
    return;
  }

  try {
    const reply = handle(db, req.method ?? 'GET', url.pathname, url.searchParams, body);
    if (reply.body === undefined) res.writeHead(reply.status).end();
    else res.writeHead(reply.status, { 'Content-Type': 'application/json; charset=utf-8' }).end(JSON.stringify(reply.body));
  } catch (e) {
    console.error(e);
    res.writeHead(500, { 'Content-Type': 'application/json' }).end('{"error":"server error"}');
  }
  console.log(`${req.method} ${req.url} ${res.statusCode}`);
}).listen(PORT, '0.0.0.0', () => console.log(`home-dashboard API on :${PORT}, db ${DB_PATH}`));
