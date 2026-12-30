// Target and limits of the dial in each mode (spec 03e, 4). No access to the page: tested in tests/web.
import { clamp, snap } from './dial-geometry.js';
import { FIXES } from './fixes.js';
import { toNumber } from './formats.js';

const OWN_TARGET_WINS_MS = 2500;
const WATER_LIMITS = { min: 30, max: 80, step: 1 };

/** Manual sets the temperature of the boiler water, every other mode that of the room (or the hot water). */
export const kindOf = mode => (mode === 'manual' ? 'manual' : 'room');

/** Limits of the hot water from a message: what the boiler allows (B146), or 30 to 80 if it does not say so. */
export function waterLimits({ w_min, w_max }) {
  const [min, max] = [toNumber(w_min), toNumber(w_max)];
  return FIXES.waterRangeOfBoiler && min < max ? { ...WATER_LIMITS, min, max } : WATER_LIMITS;
}

export class DialTargets {
  #mode = null; // null until the first message
  #limits = {};
  #first = {}; // for a mode without a target of its own: the last one of its kind
  #ofMode = new Map();
  #isKnown = false;
  #change = { atMs: -Infinity }; // the last one of a person, and its mode

  /** What applies until the thermostat says something else: { room: { limits: { min, max, step }, target }, manual: the same }. */
  constructor(kinds) {
    for (const [kind, { limits, target }] of Object.entries(kinds)) {
      this.#limits[kind] = limits;
      this.#first[kind] = target;
    }
  }

  get mode() {
    return this.#mode;
  }

  set mode(mode) {
    if (mode === this.#mode) return;
    this.#mode = mode;
    this.#isKnown = false;
  }

  /** Whether the thermostat has told the target of this mode since it was chosen. The original shows an old or built-in one until then (B126). */
  get isKnown() {
    return this.#isKnown || !FIXES.targetOfEachMode;
  }

  get limits() {
    return this.#limits[kindOf(this.mode)];
  }

  get target() {
    return this.held(this.#ofMode.get(this.mode) ?? this.#first[kindOf(this.mode)]);
  }

  /** The value inside the limits, which may have changed since. */
  held(value) {
    return clamp(value, this.limits.min, this.limits.max);
  }

  /** From the thermostat, all optional. Its target does not count shortly after a person's change in this mode (original: in any mode). */
  receive({ mode = this.mode, limits, target }, nowMs) {
    this.mode = mode;
    if (limits) this.#limits[kindOf(mode)] = limits;
    const value = toNumber(target);
    if (!Number.isFinite(value)) return;
    const ownCounts = nowMs - this.#change.atMs < OWN_TARGET_WINS_MS && (this.#change.mode === mode || !FIXES.targetOfEachMode);
    this.#isKnown = true;
    if (!ownCounts) this.#keep(value);
  }

  /** The value for a wanted one, or null if that changes nothing. */
  stepTo(wanted) {
    const value = snap(wanted, this.limits);
    return value === this.target ? null : value;
  }

  /** A person's change. */
  change(value, nowMs) {
    this.#change = { atMs: nowMs, mode: this.mode };
    this.#keep(value);
  }

  #keep(value) {
    this.#ofMode.set(this.mode, value);
    if (kindOf(this.mode) === 'room') this.#first.room = value;
  }
}
