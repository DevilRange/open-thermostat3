// What the page says about the burner protection (docs/features/F05-burner-protection.md, "When it acts, how long and why"). No access to the page: tested in tests/web.
import { clockTime, endTime, n1 } from './formats.js';
import { BURNER } from './texts-burner.js';

const STEADY_MS = 30000;
const PAUSED = ['resting', 'waiting'];
const TIME_LIMIT = 'time limit';

const hasNumbers = (...values) => values.every(Number.isFinite);
const sentences = parts => parts.filter(Boolean).join(' ');
const degrees = value => (hasNumbers(value) ? n1(value) : '');

const DAY_MS = 86400000;
const dateOf = moment => moment.toISOString().slice(0, 10);
/** "14:05", "tomorrow 14:05", else with the date. */
export function nearTime(moment, now) {
  return dateOf(moment) === dateOf(new Date(now.getTime() + DAY_MS)) ? BURNER.tomorrow(clockTime(moment)) : endTime(moment, now);
}

/**
 * Turns "seconds from now" into the text of a clock. A time once shown stays until the new one differs by more than 30 s, or it would jump
 * to and fro between two minutes. clock: HouseClock; format: nearTime.
 */
export function steadyTimes(clock, format) {
  const shown = new Map();
  return (name, fromNowS) => {
    if (!hasNumbers(fromNowS)) return ''; // left out by the thermostat: only this time is missing then
    const now = clock.now();
    const wanted = new Date(now.getTime() + fromNowS * 1000);
    if (!(Math.abs(wanted - shown.get(name)) <= STEADY_MS)) shown.set(name, wanted);
    return format(shown.get(name), now);
  };
}

/** The same for a list whose lines move on: a time stays as it was shown if it differs by at most 30 s. Takes and returns lists; '' for a time that is missing. */
export function steadyStarts(clock, format) {
  let shown = [];
  return agosS => {
    const now = clock.now();
    const wanted = agosS.map(ago => (hasNumbers(ago) ? now.getTime() - ago * 1000 : null));
    shown = wanted.map(time => (time === null ? null : shown.find(before => before !== null && Math.abs(before - time) <= STEADY_MS) ?? time));
    return shown.map(time => (time === null ? '' : format(new Date(time), now)));
  };
}

/** The end of the present pause: "15:05 at the latest" or "14:30". */
const endOf = (report, timeAt) => {
  const time = timeAt('until', report.until_left_s);
  return report.until_is === TIME_LIMIT ? BURNER.atTheLatest(time) : time;
};

export const isPaused = report => PAUSED.includes(report?.phase) && report.until_left_s > 0;

/** Home: { label, hint } during a pause, else null. */
export function pauseLine(report, timeAt) {
  if (!isPaused(report)) return null;
  const end = endOf(report, timeAt);
  if (report.phase === 'waiting') return { label: BURNER.waits(end), hint: BURNER.waitHint };
  const reason = report.reason === 'last burn' && hasNumbers(report.burn_minutes) ? BURNER.lastBurn(BURNER.minutes(report.burn_minutes)) : BURNER.lowDemand;
  return { label: BURNER.rests(end), hint: BURNER.restHint(reason, degrees(report.room_limit_c)) };
}

function reasonOf({ reason, burn_minutes: minutes, burn_ended_by: by, asks_c: asks, starts_at_c: starts }) {
  if (reason === 'last burn' && hasNumbers(minutes)) return BURNER.burnReason(BURNER.minutes(minutes), BURNER.stoppedIt[by]);
  return hasNumbers(asks, starts) ? BURNER.demandReason(n1(asks), n1(starts)) : '';
}

function pauseSentence(report, timeAt) {
  const { phase, until_is: untilIs, rest_left_s: restLeft, asks_c: asks, starts_at_c: starts } = report;
  const waitsAfterwards = phase === 'resting' && untilIs === TIME_LIMIT && hasNumbers(restLeft, asks, starts);
  const [start, end] = [timeAt('since', -(report.since_s ?? NaN)), endOf(report, timeAt)];
  return sentences([
    `${start ? BURNER.since(start, end) : BURNER.until(end)}.`,
    phase === 'waiting' && hasNumbers(asks, starts) ? BURNER.demandReason(n1(asks), n1(starts)) : reasonOf(report),
    waitsAfterwards && BURNER.afterTheRest(timeAt('rest', restLeft), n1(asks), n1(starts)),
    BURNER.earlier(degrees(report.room_limit_c)),
  ]);
}

function asideSentence({ since_s: since, aside_left_s: left, stepped_aside_because: word }, timeAt) {
  const reason = BURNER.asideReasons[word];
  const start = hasNumbers(since) && timeAt('since', -since);
  const how = start && hasNumbers(left) ? BURNER.asideUntil(start, timeAt('aside', left)) : start ? BURNER.asideSince(start) : BURNER.aside;
  return sentences([how, reason && BURNER.reason(reason)]);
}

/** Heating, row "Now": [word, sentence]; ['', ''] for a phase that this page does not know. */
export function nowTexts(report, timeAt) {
  const phase = report?.phase;
  if (isPaused(report)) return [BURNER.phases[phase], pauseSentence(report, timeAt)];
  if (phase === 'stepped aside') return [BURNER.phases[phase], asideSentence(report, timeAt)];
  // A pause whose time has run out is over, also without a new answer.
  return phase === 'ready' || PAUSED.includes(phase) ? [BURNER.phases.ready, BURNER.ready] : ['', ''];
}

/** Heating: [title, value, hint] of the last 24 hours; hours: how many are counted since the start. While the protection is off only the starts are told. */
export function dayTexts({ hours, pauses, paused_minutes: minutes, heating_starts: starts, burn_average_minutes: average }) {
  if (!hours) return [BURNER.lastHours(hours), '', BURNER.firstHour];
  return [BURNER.lastHours(hours), hasNumbers(pauses, minutes) ? BURNER.day(pauses, minutes) : '', BURNER.starts(starts, average)];
}

/** Heating, one line of the last pauses: [when and how long, reason, end]. start: text of the time when it began. */
export function eventTexts(event, start) {
  const { reason, burn_minutes: minutes, burn_ended_by: by, asks_c: asks, starts_at_c: starts, end, case: word } = event;
  const why = reason === 'last burn' && hasNumbers(minutes) ? BURNER.burnOf(BURNER.minutes(minutes), Object.hasOwn(BURNER.stoppedIt, by) && by)
    : hasNumbers(asks, starts) ? BURNER.demandOf(n1(asks), n1(starts)) : '';
  const ending = BURNER.ends[end] ?? '';
  return [BURNER.pause(start, BURNER.minutes(event.held_minutes)), why, end === 'stepped aside' && word ? BURNER.endedBecause(ending, word) : ending];
}

/** The warning at the top of Heating, or ''. */
export const hintText = report => (Object.hasOwn(BURNER.hints, report?.hint ?? '') ? BURNER.hints[report.hint] : '');

/** Advanced: 0 = as the level. */
export const restFault = minutes => (minutes === 0 || (Number.isInteger(minutes) && minutes >= 10 && minutes <= 45) ? null : BURNER.restRange);
export const limitFault = kelvin => (kelvin === 0 || (kelvin >= 0.1 && kelvin <= 0.5) ? null : BURNER.limitRange);
