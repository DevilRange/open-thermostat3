// What the dial says in each state (table in spec 03e, 4). No access to the page: tested in tests/web.
import { oneDecimal, toNumber } from './formats.js';
import { DIAL } from './texts.js';

const TONES = { heat: 'heat', cool: 'water', manual: 'manual', off: 'idle', water: 'water' };
const COOLING_GLOW = 0.5;
/** The action that counts in each mode; any other means idle. */
const ACTIONS = { heat: 'heating', cool: 'cooling', manual: 'heating', water: 'heating' };

function statusText(mode, busy) {
  if (mode === 'off') return '';
  if (mode === 'manual') return busy ? DIAL.heatingManual : DIAL.manual;
  if (!busy) return DIAL.idle;
  return { heat: DIAL.heating, cool: DIAL.cooling, water: DIAL.heatingWater }[mode];
}

function nowText(mode, current, source) {
  const known = Number.isFinite(current);
  if (mode === 'manual') return known ? DIAL.flow(oneDecimal(current)) : DIAL.flowSetpoint;
  return known ? DIAL.now(oneDecimal(current)) + source : '';
}

/** The same for a screen reader. Cooling is not said, as in the original. */
function spokenText({ mode, target, error }, heating) {
  const words = (mode === 'manual' ? DIAL.spokenManual : DIAL.spoken)(oneDecimal(target));
  return [words, heating && DIAL.spokenHeating, error].filter(Boolean).join(', ');
}

/** The name of the ring for a screen reader. Off or before the first message it is that of the page's first mode. */
export function sliderName(mode, modesOfPage) {
  const named = mode && mode !== 'off' ? mode : modesOfPage[0] ?? 'heat';
  return DIAL.modes[named].slider;
}

/**
 * state: { mode, action, target (null = not known), current, error, source, modulation, locked }; mode null = nothing received yet.
 * source: words behind the room temperature; modulation: burner power 0 to 1.
 * Returns the texts, the tone, which parts are shown and how strongly the ring glows (0 = not at all).
 */
export function describeDial(state) {
  const { mode, action, error, source = '', modulation = 0, locked = false } = state;
  if (!mode) {
    return { label: DIAL.waiting, value: DIAL.noValue, degree: false, now: '', status: DIAL.waitingStatus, tone: 'idle', waiting: true, live: false, glow: 0, spoken: DIAL.spokenWaiting };
  }
  const { label } = DIAL.modes[mode];
  const current = toNumber(state.current);
  const off = mode === 'off';
  const view = { label, degree: false, waiting: false, live: false, glow: 0, tone: 'idle' };
  if (locked) return { ...view, value: DIAL.noValue, now: nowText(mode, current, source), status: DIAL.offline, spoken: DIAL.spokenLocked };
  if (!off && state.target === null) return { ...view, value: DIAL.noValue, now: nowText(mode, current, source), status: '', tone: TONES[mode], error, spoken: DIAL.spokenUnknown };
  const busy = !off && action === ACTIONS[mode];
  const glow = mode === 'cool' ? COOLING_GLOW : modulation;
  return {
    ...view,
    value: off ? label : oneDecimal(state.target), degree: !off,
    now: nowText(mode, current, source), status: statusText(mode, busy), statusIcon: busy ? action : '',
    error, tone: error && !off ? 'danger' : TONES[mode], live: !off, showsCurrent: !off && Number.isFinite(current), glow: busy ? glow : 0,
    spoken: off ? label : spokenText(state, busy && action === 'heating'),
  };
}
