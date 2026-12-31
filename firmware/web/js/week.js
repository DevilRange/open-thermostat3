// The points of a week as the Schedule page changes them (spec 03e, 6.3). No access to the page: tested in tests/web.
// A week: { mo: [{ t: '06:30', v: 21 }], ... }, every day present, sorted by time except after changePoint. Functions return a new week.
export const DAYS = ['mo', 'tu', 'we', 'th', 'fr', 'sa', 'su'];

const FIRST_FREE_MINUTE = 6 * 60;
const HALF_HOUR = 30;
const DAY_MINUTES = 24 * 60;

const LAST = '99:99'; // a stored point without a time comes last
const sorted = points => [...points].sort((a, b) => (a.t ?? LAST).localeCompare(b.t ?? LAST));

/**
 * From the text the thermostat stores. Anything unreadable counts as empty, as the thermostat does (spec 03b, 4.1).
 * A day counts only as a list, a point only as an object, as in core/ (design-decisions.md, 69). Points without a time or value stay, as in the original, so that a person sees and can correct them.
 */
export function readWeek(text) {
  let stored;
  try {
    stored = JSON.parse(text);
  } catch {
    stored = {};
  }
  return Object.fromEntries(DAYS.map(day => {
    const points = Array.isArray(stored?.[day]) ? stored[day] : [];
    return [day, sorted(points.filter(point => typeof point === 'object' && point && !Array.isArray(point)).map(({ t, v }) => ({ ...(typeof t === 'string' && { t }), ...(Number.isFinite(v) && { v }) })))];
  }));
}

export const addPoint = (week, day, point) => ({ ...week, [day]: sorted([...week[day], point]) });
export const deletePoint = (week, day, index) => ({ ...week, [day]: week[day].toSpliced(index, 1) });
export const sortDay = (week, day) => ({ ...week, [day]: sorted(week[day]) });
/** The point keeps its place, also with a new time: sortDay puts it in order. */
export const changePoint = (week, day, index, change) => ({ ...week, [day]: week[day].with(index, { ...week[day][index], ...change }) });
export const isTaken = (points, time, exceptIndex) => points.some((point, index) => point.t === time && index !== exceptIndex);

/** Gives other days the points of this one. */
export function copyDay(week, day, targets) {
  return { ...week, ...Object.fromEntries(targets.map(target => [target, week[day].map(point => ({ ...point }))])) };
}

/** 06:00, or the next half hour without a point. */
export function freeTime(points) {
  const taken = new Set(points.map(point => point.t));
  for (let passed = 0; passed < DAY_MINUTES; passed += HALF_HOUR) {
    const minute = (FIRST_FREE_MINUTE + passed) % DAY_MINUTES;
    const time = [Math.floor(minute / 60), minute % 60].map(part => String(part).padStart(2, '0')).join(':');
    if (!taken.has(time)) return time;
  }
  return '06:00';
}

/** The temperature that a target counts as, or null if it counts as it is. limits: { lowest, highest }, also the wrong way round, as the thermostat takes them. */
export function limitedTarget(target, limits) {
  if (!limits || ![target, limits.lowest, limits.highest].every(Number.isFinite)) return null;
  const [lowest, highest] = [Math.min(limits.lowest, limits.highest), Math.max(limits.lowest, limits.highest)];
  const counted = Math.min(Math.max(target, lowest), highest);
  return counted === target ? null : counted;
}
