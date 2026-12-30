// Numbers and times as the page shows them (spec 03e, 5.5 and 6.1). No access to the page: tested in tests/web.
export const NO_NUMBER = '–';

const MINUTE_S = 60;
const HOUR_S = 3600;
const DAY_S = 86400;
const MINUTES_BELOW_S = 90 * MINUTE_S;
const HOURS_BELOW_S = 48 * HOUR_S;
const TENTHS = 10;

const tenths = number => Math.round(number * TENTHS) / TENTHS;

/** The value as a number, also from a text like "20.4"; NaN if there is none. */
export function toNumber(value) {
  return value === null || value === undefined || value === '' ? NaN : Number(value);
}

/** One decimal, without ".0". */
export function n1(value) {
  const number = toNumber(value);
  return Number.isFinite(number) ? String(tenths(number)) : NO_NUMBER;
}

/** Always one decimal, as only the dial shows it. */
export function oneDecimal(value) {
  return tenths(toNumber(value)).toFixed(1);
}

export function whole(value) {
  const number = toNumber(value);
  return Number.isFinite(number) ? String(Math.round(number)) : NO_NUMBER;
}

/** The two largest parts: "3 d 4 h", "4 h 5 min", "12 min", "40 s". */
export function duration(seconds) {
  const [days, hours, minutes] = [Math.floor(seconds / DAY_S), Math.floor((seconds % DAY_S) / HOUR_S), Math.floor((seconds % HOUR_S) / MINUTE_S)];
  if (days) return `${days} d ${hours} h`;
  if (hours) return `${hours} h ${minutes} min`;
  return minutes ? `${minutes} min` : `${Math.floor(seconds)} s`;
}

/** "06:30". Dates here are as HouseClock gives them. */
export function clockTime(date) {
  return date.toISOString().slice(11, 16);
}

/** "19:02", on another day than now with month and day as the browser's language writes them: "Jan 16, 19:02". */
export function endTime(end, now) {
  if (end.toISOString().slice(0, 10) === now.toISOString().slice(0, 10)) return clockTime(end);
  return `${end.toLocaleDateString(undefined, { month: 'short', day: 'numeric', timeZone: 'UTC' })}, ${clockTime(end)}`;
}

/** Remaining time of a hold in the words of HOME.holdLeft. untilS 0 = without an end. */
export function timeLeft(untilS, nowS, words) {
  if (!untilS) return words.endless;
  const left = untilS - nowS;
  if (left <= 0) return words.ending;
  if (left < MINUTES_BELOW_S) return words.minutes(Math.max(1, Math.round(left / MINUTE_S)));
  if (left < HOURS_BELOW_S) return words.hours(Math.round(left / HOUR_S));
  return words.days(Math.round(left / DAY_S));
}
