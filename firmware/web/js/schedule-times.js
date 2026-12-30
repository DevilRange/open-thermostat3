// The next change of the weekly schedule (spec 03e, 6.1). No access to the page: tested in tests/web.
import { FIXES } from './fixes.js';
import { clockTime } from './formats.js';

const DAY_NAMES = ['su', 'mo', 'tu', 'we', 'th', 'fr', 'sa']; // as Date.getDay counts
const SEARCHED_DAYS = 8;
const DAY_MS = 24 * 60 * 60 * 1000;

/** The point the thermostat waits for, by its own words (03c, 4.3), in the form of nextChange. null: none; undefined: it does not say, as the original. */
export function toldChange(status, now) {
  if (!FIXES.nameThePointOfTheControl || status?.nextPointTime === undefined) return undefined;
  const at = Date.parse(`${status.nextPointTime?.replace(' ', 'T')}Z`);
  if (Number.isNaN(at)) return null;
  const daysAhead = Math.max(0, Math.floor(at / DAY_MS) - Math.floor(now / DAY_MS));
  return { time: clockTime(new Date(at)), target: status.nextPointSetpoint, daysAhead, weekday: new Date(at).getUTCDay() };
}

/**
 * The first point later than this minute, or null.
 * schedule: { mo: [{ t: '06:30', v: 21 }], ... }; now: from HouseClock; daysAhead: 0 = today; weekday as Date.getDay counts.
 */
export function nextChange(schedule, now) {
  const present = clockTime(now);
  for (let daysAhead = 0; daysAhead < SEARCHED_DAYS; daysAhead += 1) {
    const weekday = (now.getUTCDay() + daysAhead) % DAY_NAMES.length;
    const points = [...(schedule[DAY_NAMES[weekday]] ?? [])].sort((a, b) => a.t.localeCompare(b.t));
    const next = points.find(point => daysAhead > 0 || point.t > present);
    if (next) return { time: next.t, target: next.v, daysAhead, weekday };
  }
  return null;
}
