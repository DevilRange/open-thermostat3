// Small picture of Hybrid's heating curve (spec 03e, 6.10). curvePoints has no access to the page: tested in tests/web.
import { el, svg } from './dom.js';
import { toNumber } from './formats.js';
import { HYBRID } from './texts-hybrid.js';

const WIDTH = 300;
const HEIGHT = 152;
const PLOT = { left: 26, right: 288, top: 10, bottom: 136 };
const OUTSIDE = { warm: 20, cold: -20, line: 10 };
const FLOW = { low: 20, high: 90, lines: [30, 50, 70, 90] };
const NUMBERS_X = 22;
const NUMBERS_DOWN = 3;
const NUMBERS_Y = 147;
const DOT_RADIUS = 4;
const DESIGN_OUTSIDE_C = -10;
const DEFAULTS = { room: 21, flowAtDesign: 55, exponent: 1.25 }; // while a field is empty or 0
const LEAST_RISE_K = 5; // the flow at the design point is at least this much warmer than the room
const LARGEST_LOAD = 1.2;

const between = (value, low, high) => Math.min(high, Math.max(low, value));
const xOf = outside => PLOT.left + (OUTSIDE.warm - between(outside, OUTSIDE.cold, OUTSIDE.warm)) / (OUTSIDE.warm - OUTSIDE.cold) * (PLOT.right - PLOT.left);
/** Not held at the upper edge: a line that ends above 90 °C goes on there without a kink. */
export const yOf = flow => PLOT.bottom - (flow - FLOW.low) / (FLOW.high - FLOW.low) * (PLOT.bottom - PLOT.top);

const designFlow = (room, flowAtDesign) => Math.max(flowAtDesign, room + LEAST_RISE_K);

/** As core/src/hybrid_curve.cpp, for values that are not saved yet. */
export function flowAtOutside({ room, flowAtDesign, exponent }, outside) {
  const load = between((room - outside) / Math.max(room - DESIGN_OUTSIDE_C, 1), 0, LARGEST_LOAD);
  return room + (designFlow(room, flowAtDesign) - room) * load ** (1 / exponent);
}

/** [[outside, flow], ...], a point every 1 K from warm to cold. */
export function curvePoints(settings) {
  const points = [];
  for (let outside = OUTSIDE.warm; outside >= OUTSIDE.cold; outside -= 1) points.push([outside, flowAtOutside(settings, outside)]);
  return points;
}

function grid() {
  const lines = [];
  for (let outside = OUTSIDE.warm; outside >= OUTSIDE.cold; outside -= OUTSIDE.line) {
    const x = xOf(outside);
    lines.push(svg('line', { x1: x, x2: x, y1: PLOT.top, y2: PLOT.bottom }), svg('text', { x, y: NUMBERS_Y, 'text-anchor': 'middle', text: outside }));
  }
  for (const flow of FLOW.lines) {
    const y = yOf(flow);
    lines.push(svg('line', { x1: PLOT.left, x2: PLOT.right, y1: y, y2: y }), svg('text', { x: NUMBERS_X, y: y + NUMBERS_DOWN, 'text-anchor': 'end', text: flow }));
  }
  return svg('g', { class: 'curve-grid' }, lines);
}

const dot = (look, [outside, flow]) => svg('circle', { class: look, cx: xOf(outside).toFixed(1), cy: yOf(flow).toFixed(1), r: DOT_RADIUS });

/** show({ room, flowAtDesign, exponent, now }): the values may be texts of fields; now: [outside, flow] or null. */
export function curvePreview() {
  const drawing = svg('g');
  const element = el('div', { class: 'row curve' },
    svg('svg', { viewBox: `0 0 ${WIDTH} ${HEIGHT}`, role: 'img', 'aria-label': HYBRID.preview }, grid(), drawing),
    el('div', { class: 'curve-note' }, HYBRID.previewNote[0], el('strong', { class: 'design', text: HYBRID.dot }), HYBRID.previewNote[1],
      el('strong', { class: 'operating', text: HYBRID.dot }), HYBRID.previewNote[2]));

  function show({ room, flowAtDesign, exponent, now }) {
    const values = {
      room: toNumber(room) || DEFAULTS.room, flowAtDesign: toNumber(flowAtDesign) || DEFAULTS.flowAtDesign, exponent: toNumber(exponent) || DEFAULTS.exponent,
    };
    const path = curvePoints(values).map(([outside, flow]) => `${xOf(outside).toFixed(1)},${yOf(flow).toFixed(1)}`).join(' ');
    drawing.replaceChildren(
      svg('polyline', { class: 'curve-line', points: path }),
      dot('design', [DESIGN_OUTSIDE_C, designFlow(values.room, values.flowAtDesign)]),
      ...(now ? [dot('operating', [now[0], between(now[1], FLOW.low, FLOW.high)])] : []));
  }
  return { element, show };
}
