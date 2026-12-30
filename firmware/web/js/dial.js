// The dial for a target temperature, with its buttons (spec 03e, 4). What it says: dial-view.js; where: dial-geometry.js;
// which target and limits: dial-targets.js.
import { RING_RADIUS, SIZE, angleOf, fractionOf, markValues, pointAt, ringPath, valueAfterKey, valueAt } from './dial-geometry.js';
import { DialTargets, kindOf } from './dial-targets.js';
import { describeDial, sliderName } from './dial-view.js';
import { el, icon, setText, svg } from './dom.js';
import { FIXES } from './fixes.js';
import { toNumber } from './formats.js';
import { DIAL } from './texts.js';

const VIBRATION_MS = 8;
const MODE_ICONS = { heat: 'flame', cool: 'snowflake', manual: 'hand', off: 'power', water: 'droplets' };
const STATUS_ICONS = { heating: 'flame', cooling: 'snowflake' };
const MARK_FROM = 104;
const MARK_TO = 111;
const END_VALUES_Y = 209;

function markLine(value, limits) {
  const angle = angleOf(value, limits);
  const [from, to] = [pointAt(angle, MARK_FROM), pointAt(angle, MARK_TO)];
  return svg('line', { class: 'dial-mark', x1: from.x.toFixed(2), y1: from.y.toFixed(2), x2: to.x.toFixed(2), y2: to.y.toFixed(2) });
}

export class Dial {
  #parts = {};
  #targets;
  #scale = {}; // the limits for which the marks are drawn
  #modes = [];
  #state = {};
  #dragging = false;
  #dragged = null; // value under the finger or mouse while dragging, apart from what the thermostat says meanwhile (B127)
  #pointer = {}; // where that was last

  /** first: limits and targets until the first message, as DialTargets wants them; onTarget(value) and onMode(mode) are called for a person's changes. */
  constructor({ first, onTarget, onMode }) {
    this.onTarget = onTarget;
    this.onMode = onMode;
    this.#targets = new DialTargets(first);
    this.element = this.#build();
    this.#draw();
  }

  /** Changes what is given: { limits, modes, mode, action, target, current, error, source, modulation, locked, next }. */
  update({ limits, modes, mode, target, next, ...state }) {
    const before = this.#targets.mode;
    this.#targets.receive({ mode, limits, target }, performance.now());
    if (this.#targets.mode !== before) {
      this.#dragged = null; // a room temperature must not become one of the water
      if (FIXES.targetOfEachMode) this.#endDrag();
    }
    if (state.locked) this.#endDrag();
    if (modes) this.#setModes(modes);
    if (next !== undefined) setText(this.#parts.next, next);
    Object.assign(this.#state, state);
    this.#draw();
  }

  #build() {
    const parts = this.#parts;
    // Knob and dot are drawn at the top and turned; the shadow of the knob turns with it, as in the original.
    const top = pointAt(0, RING_RADIUS);
    parts.marks = svg('g');
    parts.arc = svg('path', { class: 'dial-arc', d: ringPath(), pathLength: 1, 'stroke-dasharray': '1 1' });
    parts.nowDot = svg('circle', { class: 'dial-now-dot', cx: top.x, cy: top.y, r: 2.4 });
    parts.knob = svg('g', { class: 'dial-knob' },
      svg('circle', { class: 'cap', cx: top.x, cy: top.y, r: 8.5 }),
      svg('circle', { class: 'spot', cx: top.x, cy: top.y, r: 7.2 }));
    parts.grip = el('div', { class: 'dial-grip' }); // no shape of the drawing: browsers ignore touch-action there
    parts.low = svg('text', { class: 'dial-end', x: 80, y: END_VALUES_Y });
    parts.high = svg('text', { class: 'dial-end', x: 160, y: END_VALUES_Y });
    parts.label = el('div', { class: 'dial-label' });
    parts.value = el('span');
    parts.degree = el('span', { class: 'dial-degree', text: '°' });
    parts.now = el('div', { class: 'dial-now' });
    parts.status = el('div', { class: 'dial-status' });
    parts.next = el('div', { class: 'dial-next' });
    parts.spoken = el('span', { class: 'spoken', 'aria-live': 'polite' });
    parts.lower = this.#stepButton('−', DIAL.lower, -1);
    parts.raise = this.#stepButton('+', DIAL.raise, 1);
    parts.modes = el('div', { class: 'dial-modes', role: 'group', 'aria-label': DIAL.modeGroup });
    parts.face = el('div', { class: 'dial-face', role: 'slider' },
      svg('svg', { viewBox: `0 0 ${SIZE} ${SIZE}`, 'aria-hidden': 'true' },
        svg('path', { class: 'dial-track', d: ringPath() }), parts.marks, parts.arc, parts.nowDot, parts.low, parts.high, parts.knob),
      el('div', { class: 'dial-texts' }, parts.label, el('div', { class: 'dial-value' }, parts.value, parts.degree), parts.now, parts.status), parts.grip);
    this.#listen(parts.face);
    return el('div', { class: 'dial' }, parts.face, el('div', { class: 'dial-buttons' }, parts.lower, parts.modes, parts.raise), parts.next, parts.spoken);
  }

  #stepButton(sign, name, direction) {
    return el('button', { class: 'dial-step', type: 'button', 'aria-label': name, onclick: () => this.#step(this.#target + direction * this.#targets.limits.step) }, sign);
  }

  #drawScale(limits) {
    if (this.#scale.min === limits.min && this.#scale.max === limits.max) return;
    this.#scale = limits;
    this.#parts.marks.replaceChildren(...markValues(limits).map(value => markLine(value, limits)));
    setText(this.#parts.low, `${limits.min}°`);
    setText(this.#parts.high, `${limits.max}°`);
  }

  #setModes(modes) {
    if (modes.join() === this.#modes.join()) return;
    this.#modes = modes;
    this.#parts.modes.replaceChildren(...modes.map(mode =>
      el('button', { class: 'dial-mode', type: 'button', 'data-mode': mode, title: DIAL.modes[mode].button, 'aria-label': DIAL.modes[mode].button, onclick: () => this.#choose(mode) }, icon(MODE_ICONS[mode], 20))));
  }

  get #target() {
    return this.#dragged === null ? this.#targets.target : this.#targets.held(this.#dragged);
  }

  get #adjustable() {
    const { mode } = this.#targets;
    return Boolean(mode) && mode !== 'off' && !this.#state.locked && this.#targets.isKnown;
  }

  #choose(mode) {
    if (mode === this.#targets.mode || this.#state.locked) return;
    if (kindOf(mode) !== kindOf(this.#targets.mode)) this.#state.current = null; // unknown until the next message: room or water
    this.#targets.mode = mode;
    this.#draw();
    this.onMode(mode);
  }

  /** A button or key. At a limit nothing changes and nothing is sent. */
  #step(wanted) {
    const value = this.#adjustable ? this.#targets.stepTo(wanted) : null;
    if (value === null) return;
    navigator.vibrate?.(VIBRATION_MS);
    this.#change(value);
  }

  /** A person's change: shown at once and sent. */
  #change(value) {
    this.#targets.change(value, performance.now());
    this.#draw();
    this.onTarget(value);
  }

  #listen(face) {
    face.addEventListener('pointerdown', event => this.#press(event));
    face.addEventListener('pointermove', event => {
      if (this.#dragging) this.#drag(event);
    });
    face.addEventListener('pointerup', event => {
      if (!this.#dragging) return;
      this.#drag(event);
      this.#finishDrag();
    });
    face.addEventListener('pointercancel', () => {
      if (!this.#dragging) return;
      if (FIXES.dragKeepsItsValue) this.#endDrag(); // a touch that the system has taken away is no decision
      else this.#finishDrag();
      this.#draw();
    });
    face.addEventListener('keydown', event => {
      const value = this.#adjustable ? valueAfterKey(event.key, this.#target, this.#targets.limits) : null;
      if (value === null) return;
      event.preventDefault();
      this.#step(value);
    });
  }

  #place(event) {
    const box = this.#parts.face.getBoundingClientRect();
    const units = SIZE / box.width;
    return { x: (event.clientX - box.left) * units, y: (event.clientY - box.top) * units };
  }

  #press(event) {
    if (!this.#adjustable || (event.button !== 0 && FIXES.dragKeepsItsValue)) return;
    const { face, grip } = this.#parts;
    const onKnob = event.target === grip;
    if (event.pointerType === 'touch' && !onKnob) return; // so that the page can be scrolled over the dial
    face.setPointerCapture(event.pointerId);
    face.focus({ preventScroll: true });
    this.element.classList.add('dragging');
    this.#dragging = true;
    if (FIXES.dragKeepsItsValue) this.#dragged = this.#target;
    if (onKnob) this.#pointer = { x: event.clientX, y: event.clientY }; // only a move changes the value
    this.#drag(event);
  }

  #drag(event) {
    if (event.clientX === this.#pointer.x && event.clientY === this.#pointer.y) return;
    this.#pointer = { x: event.clientX, y: event.clientY };
    const { x, y } = this.#place(event);
    const value = valueAt(x, y, this.#targets.limits);
    if (value === this.#target) return;
    navigator.vibrate?.(VIBRATION_MS);
    if (FIXES.dragKeepsItsValue) this.#dragged = value;
    else this.#targets.change(value, performance.now());
    this.#draw();
  }

  /** Sends the value, also if it is the old one. The original sends it in the mode "off" too (B126). */
  #finishDrag() {
    const value = this.#target;
    this.#endDrag();
    this.#change(value);
  }

  #endDrag() {
    this.#dragging = false;
    this.#dragged = null;
    this.#pointer = {};
    this.element.classList.remove('dragging');
  }

  #draw() {
    const target = this.#target;
    const { mode, limits } = this.#targets;
    const view = describeDial({ ...this.#state, mode, target: this.#targets.isKnown ? target : null });
    const { element } = this;
    element.dataset.tone = view.tone;
    element.classList.toggle('waiting', view.waiting);
    element.classList.toggle('locked', Boolean(this.#state.locked) && !view.waiting);
    element.style.setProperty('--glow', view.glow);
    this.#drawScale(limits);
    this.#drawRing(view, target);
    this.#drawTexts(view);
    for (const end of [this.#parts.low, this.#parts.high]) end.toggleAttribute('hidden', view.waiting);
    this.#describeForReaders(view, target);
    for (const part of [this.#parts.lower, this.#parts.raise, this.#parts.grip]) part.hidden = !this.#adjustable;
    for (const element of this.#parts.modes.children) element.setAttribute('aria-pressed', String(element.dataset.mode === mode));
  }

  #drawRing(view, target) {
    const { arc, knob, grip, nowDot } = this.#parts;
    const { limits } = this.#targets;
    const share = view.waiting ? 1 : fractionOf(target, limits);
    arc.toggleAttribute('hidden', !view.live && !view.waiting);
    arc.style.strokeDashoffset = 1 - share;
    knob.toggleAttribute('hidden', !view.live);
    for (const part of [knob, grip]) part.style.transform = `rotate(${angleOf(target, limits)}deg)`;
    nowDot.toggleAttribute('hidden', !view.showsCurrent);
    if (view.showsCurrent) nowDot.style.transform = `rotate(${angleOf(toNumber(this.#state.current), limits)}deg)`;
  }

  #drawTexts(view) {
    const { label, value, degree, now, status } = this.#parts;
    setText(label, view.label);
    setText(value, view.value);
    degree.hidden = !view.degree;
    setText(now, view.now);
    now.classList.toggle('on-ring', Boolean(view.showsCurrent));
    const signature = JSON.stringify([view.error, view.status, view.statusIcon]);
    if (status.dataset.shows === signature) return;
    status.dataset.shows = signature;
    status.classList.toggle('error', Boolean(view.error));
    if (view.error) status.replaceChildren(icon('alert-triangle', 13), el('span', { role: 'alert', text: view.error }));
    else status.replaceChildren(...(view.statusIcon ? [icon(STATUS_ICONS[view.statusIcon], 12, { filled: view.statusIcon === 'heating' || !FIXES.drawSnowflakeLines })] : []), el('span', { text: view.status }));
  }

  #describeForReaders(view, target) {
    const { mode, limits } = this.#targets;
    setText(this.#parts.spoken, view.spoken);
    const attributes = {
      'aria-label': sliderName(mode, this.#modes), 'aria-valuemin': limits.min, 'aria-valuemax': limits.max,
      'aria-valuenow': this.#targets.isKnown ? target : null, 'aria-valuetext': view.spoken, 'aria-disabled': this.#adjustable ? null : 'true', tabindex: this.#adjustable ? '0' : null,
    };
    for (const [name, value] of Object.entries(attributes)) {
      if (value === null) this.#parts.face.removeAttribute(name);
      else this.#parts.face.setAttribute(name, value);
    }
  }
}
