import { createServer } from 'node:http';
import { handleAdmin } from './admin.ts';
import { handle, type Reply } from './api.ts';
import { DB_PATH, EC_CITY, PORT, WEATHER_MINUTES } from './config.ts';
import { openDb } from './db.ts';
import { startWeather } from './weather.ts';

const db = openDb(DB_PATH);
startWeather(EC_CITY, WEATHER_MINUTES);
const MAX_BODY = 100_000;

createServer(async (req, res) => {
  const url = new URL(req.url ?? '/', 'http://localhost');
  const admin = url.pathname === '/admin' || url.pathname.startsWith('/admin/');
  let raw = '';
  try {
    for await (const chunk of req) {
      raw += chunk;
      if (raw.length > MAX_BODY) throw new Error('body too large');
    }
  } catch {
    res.writeHead(413).end();
    return;
  }

  try {
    let reply: Reply;
    if (admin) {
      reply = handleAdmin(db, req.method ?? 'GET', url.pathname, url.searchParams, new URLSearchParams(raw));
    } else {
      let body: unknown = null;
      try {
        if (raw) body = JSON.parse(raw);
      } catch {
        res.writeHead(400, { 'Content-Type': 'application/json' }).end('{"error":"invalid JSON body"}');
        return;
      }
      reply = handle(db, req.method ?? 'GET', url.pathname, url.searchParams, body);
    }
    if (reply.location) res.writeHead(reply.status, { Location: reply.location }).end();
    else if (reply.html !== undefined) res.writeHead(reply.status, { 'Content-Type': 'text/html; charset=utf-8' }).end(reply.html);
    else if (reply.body !== undefined) res.writeHead(reply.status, { 'Content-Type': 'application/json; charset=utf-8' }).end(JSON.stringify(reply.body));
    else res.writeHead(reply.status).end();
  } catch (e) {
    console.error(e);
    res.writeHead(500, { 'Content-Type': 'application/json' }).end('{"error":"server error"}');
  }
  console.log(`${req.method} ${req.url} ${res.statusCode}`);
}).listen(PORT, '0.0.0.0', () => console.log(`home-dashboard API on :${PORT} (admin: /admin), db ${DB_PATH}`));
