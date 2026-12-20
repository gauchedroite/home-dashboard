export const PORT = Number(process.env.PORT ?? 8080);
export const DB_PATH = process.env.DB_PATH ?? 'data/home-dashboard.db';
// Environment Canada city page id. qc-126 = Gatineau.
export const EC_CITY = process.env.EC_CITY ?? 'qc-126';
export const WEATHER_MINUTES = Number(process.env.WEATHER_MINUTES ?? 30);
