// What Home says about the hold, the schedule and the boiler (spec 03e, 6.1). No access to the page: tested in tests/web.
import { clamp } from './dial-geometry.js';
import { waterLimits } from './dial-targets.js';
import { FIXES } from './fixes.js';
import { endTime, n1, timeLeft, toNumber } from './formats.js';
import { isBoilerSensor, VENDORS_SOURCE } from './outside-view.js';
import { nextChange, toldChange } from './schedule-times.js';
import { HOME } from './texts.js';

const HOLD_TONES = { boost: 'heat', away: 'manual', vacation: 'water' };
const MINUTES_PER_HOUR = 60;
/** What Boost does until a person sets something else, always in the original. */
export const BOOST = { warmerK: 2, minutes: 60 };
const NO_SETPOINT_C = 10; // a water setpoint of 10 or less means: no heating

/** undefined: not known yet, and the boiler's sensor is the default. */
const isFromBoiler = source => source === undefined || source === VENDORS_SOURCE || isBoilerSensor(source);

/** Whether this tile shows a value that is no longer renewed (B105, decision 58). A fault of the boiler is told over a working connection. */
export function isTileOld(name, otStatus, outsideSource) {
  return FIXES.paleTilesWithoutBoiler && otStatus === 'No connection' && (name !== 'outside' || isFromBoiler(outsideSource));
}

/** End of a hold on the clock of the browser, from a message of this moment, if the thermostat has no time and tells only how long it still lasts (B37). */
export function countedEnd({ holdUntil, holdLeft }, nowS) {
  return FIXES.tellTimeLeftWithoutClock && !holdUntil && Number.isFinite(holdLeft) ? nowS + holdLeft : undefined;
}

/** The running hold from a status message, or null. countedUntil: from countedEnd. */
export function holdOf(message) {
  const mode = message?.holdMode;
  return Object.hasOwn(HOLD_TONES, mode) ? { mode, target: message.holdSetpoint, until: message.holdUntil, countedUntil: message.countedUntil } : null;
}

/** boost: { warmerK, minutes } from the settings; roomK: how much warmer the room dial can still be set (F07). */
function boostLine({ warmerK, minutes }, roomK) {
  const [hours, rest] = [Math.floor(minutes / MINUTES_PER_HOUR), minutes % MINUTES_PER_HOUR];
  const time = [hours && HOME.hours(hours), rest && HOME.minutes(rest)].filter(Boolean).join(' ');
  return HOME.boostLine(n1(Math.max(0, Math.min(warmerK, roomK))), time);
}

/** Second line of a quick action: what it would do, or the time left while it runs. message: the last one from the thermostat. */
export function holdButtonLine(mode, { message, boost = BOOST, nowS }) {
  const hold = holdOf(message);
  if (hold?.mode === mode) return timeLeft(hold.countedUntil ?? hold.until, nowS, HOME.holdLeft);
  if (mode !== 'boost' || !FIXES.configurableBoost) return HOME.holds[mode].line;
  // Boost counts from the target before another hold, which is not sent; so nothing can be said about the limit then.
  const roomK = hold ? Infinity : toNumber(message.c_max) - toNumber(message.c_target);
  return boostLine(boost, Number.isNaN(roomK) ? Infinity : roomK);
}

const endOf = (hold, clock) => endTime(clock.at(hold.until), clock.now());

/** The row "Hold": text and tone. */
export function holdStatus(hold, clock, nowS) {
  const end = hold.until ? HOME.until(endOf(hold, clock)) : timeLeft(hold.countedUntil, nowS, HOME.holdLeft);
  return [HOME.holdStatus(HOME.holds[hold.mode].name, n1(hold.target), end), HOLD_TONES[hold.mode]];
}

function whenText({ time, daysAhead, weekday }) {
  if (daysAhead === 0) return time;
  return `${time} ${daysAhead === 1 ? HOME.tomorrow : HOME.weekdays[weekday]}`;
}

/** The line below the dial: the end of the hold, else the next point of the schedule, else nothing. status: from /system-status, may say which point the thermostat waits for. */
export function nextLine({ mode, hold, schedule, status }, clock, nowS) {
  if (mode !== 'heat') return '';
  if (hold?.countedUntil) return HOME.holdNextLeft(HOME.holds[hold.mode].name, n1(hold.target), timeLeft(hold.countedUntil, nowS, HOME.holdLeft));
  if (hold) {
    const end = hold.until ? HOME.until(endOf(hold, clock)) : HOME.untilCancelled;
    return HOME.holdNext(HOME.holds[hold.mode].name, n1(hold.target), end);
  }
  const told = toldChange(status, clock.now());
  const next = told === undefined ? schedule && nextChange(schedule, clock.now()) : told;
  return next ? HOME.scheduleNext(n1(next.target), whenText(next)) : '';
}

export function openThermStatus(status) {
  return [status.otStatus, status.otStatus === 'OK' ? 'ok' : 'fault'];
}

export function roomSensorStatus({ sensorType, sensorState }) {
  return sensorState === 'OK' ? [sensorType, 'ok'] : [HOME.sensorStatus(sensorType, sensorState), 'fault'];
}

export function setpointStatus(algorithm, chTarget) {
  const target = toNumber(chTarget);
  const words = target > NO_SETPOINT_C ? `${n1(target)}°` : HOME.setpointOff; // an unknown value also counts as off
  const name = HOME.algorithms[algorithm];
  return name ? HOME.setpointStatus(name, words) : words;
}

/** The limits of the dial, or nothing if the message has none; then the old ones stay. */
export function limitsOf({ c_min: min, c_max: max, c_step: step }) {
  const limits = { min: toNumber(min), max: toNumber(max), step: toNumber(step) };
  return Object.values(limits).every(Number.isFinite) ? limits : undefined;
}

/** The second line of the link to the hot water, with the target its dial shows. */
export function waterLine({ w_mode: mode, w_action: action, w_target, ...range }) {
  if (mode === 'off') return HOME.waterOff;
  const { min, max } = waterLimits(range);
  const target = FIXES.waterRangeOfBoiler ? clamp(toNumber(w_target), min, max) : w_target;
  return action === 'heating' ? HOME.waterHeating(n1(target)) : HOME.waterOn(n1(target));
}
