// Angles, places and steps of the dial (spec 03e, 4). Angles in degrees clockwise from the top, lengths in units of the
// 240 x 240 drawing. No access to the page: tested in tests/web.
export const SIZE = 240;
export const MIDDLE = SIZE / 2;
export const RING_RADIUS = 100;
export const START_DEG = 225;
export const SWEEP_DEG = 270;

const MARKS_PER_SPAN = 6;
const DECIMALS = 2; // finer than any step, coarse enough to hide errors like 21.499999
const PAGE_STEPS = 10;

export const clamp = (value, low, high) => Math.min(Math.max(value, low), high);
const tidy = value => Number(value.toFixed(DECIMALS));

/** Where a value lies between the limits, 0 to 1. */
export function fractionOf(value, { min, max }) {
  return max > min ? clamp((value - min) / (max - min), 0, 1) : 0;
}

export function angleOf(value, limits) {
  return START_DEG + SWEEP_DEG * fractionOf(value, limits);
}

export function pointAt(angleDeg, radius) {
  const radians = (angleDeg * Math.PI) / 180;
  return { x: MIDDLE + radius * Math.sin(radians), y: MIDDLE - radius * Math.cos(radians) };
}

/** SVG path of the whole ring from its start to its end. */
export function ringPath() {
  const from = pointAt(START_DEG, RING_RADIUS);
  const to = pointAt(START_DEG + SWEEP_DEG, RING_RADIUS);
  return `M${from.x.toFixed(2)} ${from.y.toFixed(2)}A${RING_RADIUS} ${RING_RADIUS} 0 1 1 ${to.x.toFixed(2)} ${to.y.toFixed(2)}`;
}

/** Distance between two marks: a sixth of the span, rounded to 1, 2, 5 or 10 times a power of ten. */
export function markStep(span) {
  const wanted = span / MARKS_PER_SPAN;
  const power = 10 ** Math.floor(Math.log10(wanted));
  const share = wanted / power;
  if (share < 1.5) return power;
  if (share < 3) return 2 * power;
  return share < 7 ? 5 * power : 10 * power;
}

/** Values at which a mark stands. */
export function markValues({ min, max }) {
  if (!(max > min)) return [];
  const step = markStep(max - min);
  const count = Math.floor((max - min) / step + 1e-6);
  return Array.from({ length: count + 1 }, (_, index) => tidy(min + index * step));
}

/** The nearest value that is a whole number of steps above the minimum, within the limits. */
export function snap(value, { min, max, step }) {
  return tidy(clamp(min + Math.round((value - min) / step) * step, min, max));
}

/** The value that belongs to a place in the drawing. In the gap at the bottom the nearer end counts. */
export function valueAt(x, y, limits) {
  const angle = (Math.atan2(x - MIDDLE, MIDDLE - y) * 180) / Math.PI;
  const along = (angle - START_DEG + 720) % 360;
  const gap = 360 - SWEEP_DEG;
  let share = along / SWEEP_DEG;
  if (along > SWEEP_DEG) share = along - SWEEP_DEG < gap / 2 ? 1 : 0;
  return snap(limits.min + share * (limits.max - limits.min), limits);
}

/** The value after a key press, or null if the key does nothing. */
export function valueAfterKey(key, value, limits) {
  const { min, max, step } = limits;
  const page = (max - min) / PAGE_STEPS;
  const moves = {
    ArrowUp: value + step, ArrowRight: value + step, ArrowDown: value - step, ArrowLeft: value - step,
    PageUp: value + page, PageDown: value - page, Home: min, End: max,
  };
  return Object.hasOwn(moves, key) ? snap(moves[key], limits) : null;
}
