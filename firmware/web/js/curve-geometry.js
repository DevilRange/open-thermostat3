// The heating curve in the drawing of the curve editor (spec 03e, 6.10). Water temperature = offset + slope x outside.
// Lengths in units of the 320 x 190 drawing. No access to the page: tested in tests/web.
import { FIXES } from './fixes.js';

export const PLOT = { left: 26, right: 312, top: 8, bottom: 172, width: 320, height: 190 };
export const FLOW = { min: 20, max: 80 };
export const OUTSIDE = { warm: 20, cold: -30 };
const CLOSEST_K = 5; // between the two handles after a move
const TOO_CLOSE_K = 0.5;
export const HANDLES = { warm: 15, cold: -25 }; // where the handles stand at first

const clamp = (value, low, high) => Math.min(Math.max(value, low), high);
const rounded = (value, decimals) => Math.round(value * 10 ** decimals) / 10 ** decimals; // toFixed rounds some halves down

export const xOf = outside => PLOT.left + ((OUTSIDE.warm - outside) / (OUTSIDE.warm - OUTSIDE.cold)) * (PLOT.right - PLOT.left);
export const yOf = flow => PLOT.bottom - ((flow - FLOW.min) / (FLOW.max - FLOW.min)) * (PLOT.bottom - PLOT.top);
export const outsideAtX = x => OUTSIDE.warm - ((x - PLOT.left) / (PLOT.right - PLOT.left)) * (OUTSIDE.warm - OUTSIDE.cold);
export const flowAtY = y => FLOW.min + ((PLOT.bottom - y) / (PLOT.bottom - PLOT.top)) * (FLOW.max - FLOW.min);

/** Place of a measured pair, held inside the plot area. */
export function dotAt(outside, flow) {
  return { x: clamp(xOf(outside), PLOT.left, PLOT.right), y: clamp(yOf(flow), PLOT.top, PLOT.bottom) };
}

/** CH min and CH max as limits of the line; 0 means that there is none. */
export function limitsOf(chMin, chMax) {
  return { low: Math.max(FLOW.min, chMin || 0), high: Math.min(FLOW.max, chMax || FLOW.max) };
}

const lineAt = (outside, { offset, slope }) => offset + slope * outside;

export const flowAt = (outside, curve, { low, high }) => clamp(lineAt(outside, curve), low, high);

/** The points of the line, one for every degree outside. */
export function linePoints(curve, limits) {
  const count = OUTSIDE.warm - OUTSIDE.cold + 1;
  return Array.from({ length: count }, (_, index) => {
    const outside = OUTSIDE.warm - index;
    return [xOf(outside), yOf(flowAt(outside, curve, limits))];
  });
}

/**
 * Where the handles are shown, { warm, cold } in degrees outside. places: where a person has left them.
 * Corrected (B104), a handle does not stand beyond the place where the line meets a limit. The original leaves both where they
 * were at first; a move there takes the limited height for the line and so loses the slope.
 */
export function shownPlaces(places, curve, { low, high }) {
  if (!FIXES.keepCurveAtLimits) return HANDLES;
  if (!(curve.slope < 0)) return places;
  const warm = Math.min(places.warm, (low - curve.offset) / curve.slope);
  const cold = Math.max(places.cold, (high - curve.offset) / curve.slope);
  return warm - cold <= TOO_CLOSE_K ? places : { warm, cold };
}

/**
 * The line after a handle was moved to { outside, flow }: { curve, places }. places and before: where the handles stood and
 * the line, when the drag began or the key was pressed. The line turns around the other handle.
 */
export function moveHandle(name, { outside, flow }, places, before, limits) {
  if (!FIXES.keepCurveAtLimits) return moveAsOriginal(name, flow, before, limits);
  const other = name === 'warm' ? places.cold : places.warm;
  const pivot = lineAt(other, before);
  const held = clamp(flow, limits.low, limits.high);
  const moved = name === 'warm'
    ? { outside: clamp(outside, other + CLOSEST_K, OUTSIDE.warm), flow: Math.min(held, pivot) }
    : { outside: clamp(outside, OUTSIDE.cold, other - CLOSEST_K), flow: Math.max(held, pivot) };
  return { curve: lineThrough(moved, { outside: other, flow: pivot }), places: { ...places, [name]: moved.outside } };
}

function moveAsOriginal(name, flow, before, limits) {
  const other = HANDLES[name === 'warm' ? 'cold' : 'warm'];
  const moved = { outside: HANDLES[name], flow: clamp(flow, FLOW.min, FLOW.max) };
  return { curve: lineThrough(moved, { outside: other, flow: flowAt(other, before, limits) }), places: HANDLES };
}

function lineThrough(moved, other) {
  const slope = (moved.flow - other.flow) / (moved.outside - other.outside);
  return { slope: rounded(slope, 2), offset: rounded(moved.flow - slope * moved.outside, 1) };
}

/** Where a key moves a handle that stands at outside, or null. Corrected (B104), left and right move it sideways. */
export function placeAfterKey(key, outside, curve, limits) {
  const flow = FIXES.keepCurveAtLimits ? lineAt(outside, curve) : flowAt(outside, curve, limits);
  if (key === 'ArrowUp') return { outside, flow: flow + 1 };
  if (key === 'ArrowDown') return { outside, flow: flow - 1 };
  if (key !== 'ArrowLeft' && key !== 'ArrowRight') return null;
  const warmer = key === 'ArrowLeft';
  if (!FIXES.keepCurveAtLimits) return { outside, flow: flow + (warmer ? -1 : 1) };
  return { outside: Math.round(outside + (warmer ? 1 : -1)), flow };
}
