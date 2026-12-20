// Environment Canada city page (MSC open data) → the `weather` field of /dashboard.
// https://api.weather.gc.ca/collections/citypageweather-realtime/items/<city>?f=json
import { addDays, fmt } from './dates.ts';

export type Icon = 'clear' | 'partly-cloudy' | 'cloudy' | 'rain' | 'snow' | 'sleet' | 'storm' | 'fog';

export type Weather = {
  now: { icon: Icon; temp: number; text: string } | null;
  today: { min: number | null; max: number | null };
  forecast: { date: string; icon: Icon; min: number | null; max: number | null }[];
};

// Environment Canada icon codes (0–48; 30+ are night versions).
// ponytail: grouped by EC's published names; any code not listed shows as cloudy.
const ICONS: Record<Icon, number[]> = {
  clear: [0, 1, 30, 31],
  'partly-cloudy': [2, 32],
  cloudy: [3, 4, 10, 22, 33, 34, 43],
  rain: [5, 6, 11, 12, 13, 28, 35, 36],
  sleet: [7, 14, 15, 27, 37],
  snow: [8, 16, 17, 18, 25, 26, 38, 40],
  storm: [9, 19, 39, 41, 42, 46, 47, 48],
  fog: [20, 21, 23, 24, 44, 45],
};
const ICON_BY_CODE = new Map<number, Icon>(
  Object.entries(ICONS).flatMap(([icon, codes]) => codes.map((c): [number, Icon] => [c, icon as Icon])),
);

export function iconFor(code: unknown): Icon {
  return ICON_BY_CODE.get(Number(code)) ?? 'cloudy';
}

/** Turns an EC city page into the contract's weather, as seen on `today`. */
export function parseCityPage(page: any, today: string): Weather {
  const p = page?.properties ?? {};
  const cc = p.currentConditions;
  const temp = cc?.temperature?.value?.en;
  const now = typeof temp === 'number'
    ? { icon: iconFor(cc.iconCode?.value), temp: Math.round(temp), text: cc.condition?.fr ?? '' }
    : null;

  // Periods alternate day (high) and night (low), starting on the day the forecast was issued.
  const issued = p.forecastGroup?.timestamp?.en;
  let date = issued ? fmt(new Date(issued)) : today;
  const days = new Map<string, { date: string; icon: Icon | null; min: number | null; max: number | null }>();
  for (const f of p.forecastGroup?.forecasts ?? []) {
    const t = f.temperatures?.temperature?.[0];
    const value = typeof t?.value?.en === 'number' ? t.value.en : null;
    const icon = iconFor(f.abbreviatedForecast?.icon?.value);
    const day = days.get(date) ?? { date, icon: null, min: null, max: null };
    days.set(date, day);
    if (t?.class?.en === 'high') {
      day.max = value;
      day.icon = icon; // the day period's sky wins over the night's
    } else {
      day.min = value;
      day.icon ??= icon;
      date = addDays(date, 1);
    }
  }

  const t = days.get(today);
  return {
    now,
    today: { min: t?.min ?? null, max: t?.max ?? null },
    forecast: [...days.values()]
      .filter((d) => d.date > today)
      .slice(0, 5)
      .map((d) => ({ date: d.date, icon: d.icon ?? 'cloudy', min: d.min, max: d.max })),
  };
}

// The latest page, kept in memory. Parsed on each request so "today" rolls over at midnight.
let latest: unknown = null;

export function currentWeather(today: string): Weather | null {
  return latest ? parseCityPage(latest, today) : null;
}

async function refresh(city: string): Promise<void> {
  try {
    const res = await fetch(`https://api.weather.gc.ca/collections/citypageweather-realtime/items/${city}?f=json`, {
      signal: AbortSignal.timeout(30_000),
    });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    latest = await res.json();
  } catch (e) {
    // Keep the previous page: a stale forecast beats none.
    console.error(`weather: ${e instanceof Error ? e.message : e}`);
  }
}

/** Fetches now, then every `minutes`. */
export function startWeather(city: string, minutes: number): void {
  void refresh(city);
  setInterval(() => void refresh(city), minutes * 60_000).unref();
}
