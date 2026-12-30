// The heating curve as a drawing with two handles (spec 03e, 6.10).
import { FLOW, HANDLES, OUTSIDE, PLOT, dotAt, flowAt, flowAtY, limitsOf, linePoints, moveHandle, outsideAtX, placeAfterKey, shownPlaces, xOf, yOf } from './curve-geometry.js';
import { el, svg } from './dom.js';
import { FIXES } from './fixes.js';
import { n1 } from './formats.js';
import { CURVE } from './texts.js';

const GRID_OUTSIDE_K = 10;
const GRID_FLOW_K = 20;
const NUMBERS_BELOW_Y = 185;
const NUMBERS_LEFT_X = 22;
const NUMBER_DROP = 3;
const HANDLE_RADIUS = 7;
const DOT_RADIUS = 4;

const steps = (first, last, step) => Array.from({ length: Math.round((last - first) / step) + 1 }, (_, index) => first + index * step);

function grid() {
  const { left, right, top, bottom } = PLOT;
  return [
    ...steps(FLOW.min, FLOW.max, GRID_FLOW_K).flatMap(flow => [
      svg('line', { class: 'curve-grid', x1: left, x2: right, y1: yOf(flow), y2: yOf(flow) }),
      svg('text', { class: 'curve-number', x: NUMBERS_LEFT_X, y: yOf(flow) + NUMBER_DROP, 'text-anchor': 'end', text: flow })]),
    ...steps(OUTSIDE.cold, OUTSIDE.warm, GRID_OUTSIDE_K).flatMap(outside => [
      svg('line', { class: 'curve-grid', x1: xOf(outside), x2: xOf(outside), y1: top, y2: bottom }),
      svg('text', { class: 'curve-number', x: xOf(outside), y: NUMBERS_BELOW_Y, 'text-anchor': 'middle', text: outside })]),
  ];
}

export class CurveEditor {
  #curve = { offset: 0, slope: 0 };
  #limits = limitsOf(0, 0);
  #places = HANDLES; // where a person has left the handles
  #before; // the line when the present move began
  #low = svg('line', { class: 'curve-limit', x1: PLOT.left, x2: PLOT.right });
  #high = svg('line', { class: 'curve-limit', x1: PLOT.left, x2: PLOT.right });
  #line = svg('path', { class: 'curve-line' });
  #target = svg('circle', { class: 'curve-dot target', r: DOT_RADIUS, hidden: true });
  #present = svg('circle', { class: 'curve-dot', r: DOT_RADIUS, hidden: true });
  #handles = {};

  /** onChange({ offset, slope }) is called for each move of a handle. */
  constructor(onChange) {
    this.onChange = onChange;
    for (const name of Object.keys(HANDLES)) this.#handles[name] = this.#buildHandle(name);
    this.drawing = svg('svg', { viewBox: `0 0 ${PLOT.width} ${PLOT.height}`, role: 'application', 'aria-label': CURVE.editor },
      grid(), this.#low, this.#high, this.#line, this.#target, this.#present, Object.values(this.#handles));
    this.element = el('div', { class: 'curve' }, this.drawing, el('div', { class: 'curve-note', text: CURVE.editorNote }));
  }

  /** Values of the fields on the page, as texts or numbers. */
  setCurve({ offset, slope, chMin, chMax }) {
    this.#curve = { offset: offset || 0, slope: slope || 0 };
    this.#limits = limitsOf(chMin, chMax);
    this.#draw();
  }

  /** What the thermostat measures: outside temperature, water setpoint and water now. */
  setLive({ outsideTemp, chTarget, chTemp }) {
    for (const [dot, flow] of [[this.#target, chTarget], [this.#present, chTemp]]) {
      const known = Number.isFinite(outsideTemp) && Number.isFinite(flow);
      dot.toggleAttribute('hidden', !known);
      if (!known) continue;
      const { x, y } = dotAt(outsideTemp, flow);
      dot.setAttribute('cx', x);
      dot.setAttribute('cy', y);
    }
  }

  #buildHandle(name) {
    const handle = svg('circle', {
      class: 'curve-handle', r: HANDLE_RADIUS, role: 'slider', tabindex: '0',
      'aria-valuemin': FLOW.min, 'aria-valuemax': FLOW.max,
      onkeydown: event => {
        const place = placeAfterKey(event.key, this.#shown[name], this.#curve, this.#limits);
        if (!place) return;
        event.preventDefault();
        this.#begin();
        this.#move(name, place);
      },
      onpointerdown: event => {
        handle.setPointerCapture(event.pointerId);
        handle.focus({ preventScroll: true });
        this.#begin();
      },
      onpointermove: event => {
        if (handle.hasPointerCapture(event.pointerId)) this.#move(name, this.#placeUnder(event));
      },
    });
    return handle;
  }

  get #shown() {
    return shownPlaces(this.#places, this.#curve, this.#limits);
  }

  #placeUnder(event) {
    const box = this.drawing.getBoundingClientRect();
    const units = PLOT.width / box.width;
    return { outside: Math.round(outsideAtX((event.clientX - box.left) * units)), flow: flowAtY((event.clientY - box.top) * units) };
  }

  /** The handles stay where they are shown now, and the line turns around the other one, however many steps the move has. */
  #begin() {
    this.#places = this.#shown;
    this.#before = this.#curve;
  }

  #move(name, place) {
    const from = FIXES.keepCurveAtLimits ? this.#before : this.#curve; // the original goes on from the rounded line it has just drawn
    const { curve, places } = moveHandle(name, place, this.#places, from, this.#limits);
    this.#places = places;
    this.onChange(curve);
  }

  #draw() {
    const { low, high } = this.#limits;
    for (const [line, flow] of [[this.#low, low], [this.#high, high]]) {
      line.setAttribute('y1', yOf(flow));
      line.setAttribute('y2', yOf(flow));
    }
    this.#line.setAttribute('d', `M${linePoints(this.#curve, this.#limits).join('L')}`);
    for (const [name, handle] of Object.entries(this.#handles)) {
      const outside = this.#shown[name];
      const flow = flowAt(outside, this.#curve, this.#limits);
      handle.setAttribute('cx', xOf(outside));
      handle.setAttribute('cy', yOf(flow));
      handle.setAttribute('aria-label', CURVE.handle(n1(outside)));
      handle.setAttribute('aria-valuenow', n1(flow));
    }
  }
}
