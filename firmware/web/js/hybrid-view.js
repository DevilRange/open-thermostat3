// What the Hybrid page shows and what a profile of Quick setup fills in (spec 03e, 6.8). No access to the page: tested in tests/web.
// state: the answer of /algo-state (spec 04b, 4.8); null means "not known".
import { FIXES } from './fixes.js';
import { NO_NUMBER, n1, toNumber } from './formats.js';
import { HYBRID } from './texts-hybrid.js';

export const HYBRID_ALGORITHM = 3;

const FLAGS = ['calibrating', 'coasting', 'heatLimited', 'condGuard', 'openWindow', 'reachAssist', 'pwmId14Hold', 'dhwBoost'];
const SECONDS_PER_MINUTE = 60;
const NO_HEAT_PUMP = [0, 1]; // appliance types

const algorithmName = state => HYBRID.algorithms[state.heatingAlgorithm] ?? HYBRID.algorithms[0];
/** A missing value counts as running, as in the original. */
export const isRunning = state => state.active !== false;
const isKnown = value => Number.isFinite(toNumber(value));
const signed = value => (value > 0 ? `+${n1(value)}` : n1(value));

/** The banner about the state of Hybrid: { tone, text, link } or null. link: with the button to Heating. */
export function stateBanner(state) {
  if (state.heatingAlgorithm !== HYBRID_ALGORITHM) return { tone: 'warning', text: HYBRID.notSelected(algorithmName(state)), link: true };
  if (!isRunning(state)) return { tone: 'warning', text: HYBRID.manual, link: false };
  return state.ffAbsent ? { tone: 'info', text: HYBRID.withoutOutside, link: true } : null;
}

/** appliance: the type chosen on the page, saved or not. */
export const looksLikeHeatPump = (state, appliance) => isRunning(state) && Boolean(state.hpLikely) && NO_HEAT_PUMP.includes(appliance) && !state.ffAbsent; // toutEff keeps its last value when the outside value is lost

function controlStatus(state) {
  if (isRunning(state)) return [HYBRID.active, 'ok'];
  return state.heatingAlgorithm === HYBRID_ALGORITHM ? [HYBRID.paused, 'fault'] : [HYBRID.off(algorithmName(state)), 'fault'];
}

function flagStatus(state) {
  const set = FLAGS.filter(flag => state[flag]).map(flag => HYBRID.flags[flag]);
  return set.length ? [set.join(' · '), 'manual'] : [HYBRID.normal, 'ok'];
}

// The original calculates with null as with 0 and shows "0%" or "0 min" before there are any figures (B94).
const isShown = value => isKnown(value) || !FIXES.showUnknownAsDash;
const figure = value => (isShown(value) ? String(Math.round(value)) : NO_NUMBER);
const share = value => (isShown(value) ? HYBRID.percent(figure(value)) : NO_NUMBER);
const degrees = value => HYBRID.degrees(n1(value));

/** A boiler may tell only one of the two, or none. */
function lifetimeStarts({ burnerStarts, burnerHours }) {
  return isShown(burnerStarts) || isShown(burnerHours) ? HYBRID.startsValue(figure(burnerStarts), figure(burnerHours)) : NO_NUMBER;
}

/** name of a status row -> [text, tone] */
export function statusTexts(state) {
  return {
    control: controlStatus(state),
    target: [isRunning(state) ? degrees(state.tset) : NO_NUMBER],
    room: [HYBRID.roomValue(n1(state.roomTemp), n1(state.roomSetpoint))],
    correction: [HYBRID.kelvin(signed(state.trim))],
    outside: [state.ffAbsent ? HYBRID.notAvailable : degrees(state.toutEff)],
    status: flagStatus(state),
    curveFlow: [degrees(state.tsetFF)],
    attenuated: [degrees(state.toutAtt)],
    duty: [HYBRID.dutyValue(share(state.dutyPct), figure(state.dm))],
    starts: [lifetimeStarts(state)],
    boiler: [state.capacityKw ? HYBRID.boilerValue(state.capacityKw, state.minModPct) : NO_NUMBER],
    capabilities: [state.capMap || NO_NUMBER],
    state: [state.state || NO_NUMBER],
    dayStarts: [String(state.kpiStarts24h)],
    burning: [HYBRID.minutes(state.kpiBurnMin24h)],
    average: [isShown(state.kpiMeanBurnSec) ? HYBRID.minutes(n1(state.kpiMeanBurnSec / SECONDS_PER_MINUTE)) : NO_NUMBER],
    error: [HYBRID.errorValue(n1(state.kpiRmsErrK))],
    condensing: [share(state.kpiTretBelowPct)],
  };
}

// Profiles of Quick setup. fill: values as they are; atMost, atLeast: limits for a value that the other table gives.
const SOURCES = [
  { fill: { minBurnSec: 180, minOffSec: 300, maxCyclesH: 6, dmRelease: 30, rampLimit: 2, condTarget: 52, boilerFloor: 0 }, atLeast: { maxPreheatMin: 180 } },
  { fill: { minBurnSec: 180, minOffSec: 300, maxCyclesH: 6, dmRelease: 30, rampLimit: 2, condTarget: 0, boilerFloor: 50 }, atLeast: { maxPreheatMin: 180 } },
  {
    fill: { minBurnSec: 600, minOffSec: 600, maxCyclesH: 3, dmRelease: 60, rampLimit: 0.5, condTarget: 0, boilerFloor: 0 },
    atMost: { flowAtDesign: 45, trimAuth: 5, kpBase: 2 }, atLeast: { maxPreheatMin: 300 },
  },
  {
    fill: { minBurnSec: 600, minOffSec: 600, maxCyclesH: 3, dmRelease: 60, rampLimit: 0.5, condTarget: 52, boilerFloor: 0 },
    atMost: { flowAtDesign: 50, trimAuth: 6, kpBase: 2 }, atLeast: { maxPreheatMin: 240 },
  },
];
const EMITTERS = [
  { fill: { emitExp: 1.3, flowAtDesign: 60, trimAuth: 10, kpBase: 3, emitterCap: 0, maxPreheatMin: 180 } },
  {
    fill: { emitExp: 1.1, flowAtDesign: 40, trimAuth: 5, kpBase: 2, emitterCap: 50, maxPreheatMin: 300 },
    atMost: { rampLimit: 1, condTarget: 50 }, atLeast: { minBurnSec: 300 }, // 0 stays 0: the condensing guard is off then
  },
  { fill: { emitExp: 1.2, flowAtDesign: 50, trimAuth: 8, kpBase: 2.5, emitterCap: 0, maxPreheatMin: 240 } },
  { fill: { emitExp: 1, flowAtDesign: 55, trimAuth: 8, kpBase: 2.5, emitterCap: 0, maxPreheatMin: 180 } },
];
const WEIGHT_HOURS = [15, 25, 40];
const WEIGHT_UP_TO_H = [18, 30];

/** name of a setting -> value, for the numbers of the three lists. */
export function profile(source, emitter, weight) {
  const values = { applType: source, ...SOURCES[source].fill, ...EMITTERS[emitter].fill, bldTimeConstH: WEIGHT_HOURS[weight] };
  for (const { atMost = {}, atLeast = {} } of [SOURCES[source], EMITTERS[emitter]]) {
    for (const [name, limit] of Object.entries(atMost)) values[name] = Math.min(values[name], limit);
    for (const [name, limit] of Object.entries(atLeast)) values[name] = Math.max(values[name], limit);
  }
  return values;
}

/** What the three lists show at first, from the stored settings. */
export function firstChoices(state) {
  const distance = ({ fill }) => Math.abs(fill.emitExp - state.emitExp);
  const nearest = EMITTERS.reduce((best, emitter) => (distance(emitter) <= distance(best) ? emitter : best));
  const weight = WEIGHT_UP_TO_H.findIndex(hours => state.bldTimeConstH <= hours);
  return { wzAppl: state.applType, wzEmit: EMITTERS.indexOf(nearest), wzBld: weight < 0 ? WEIGHT_UP_TO_H.length : weight };
}
