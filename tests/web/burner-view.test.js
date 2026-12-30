// The words about the burner protection, with the examples of docs/features/F05-burner-protection.md.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { dayTexts, eventTexts, hintText, isPaused, limitFault, nearTime, nowTexts, pauseLine, restFault, steadyStarts, steadyTimes } from '../../firmware/web/js/burner-view.js';
import { clockTime } from '../../firmware/web/js/formats.js';
import { BURNER } from '../../firmware/web/js/texts-burner.js';

const START_MS = Date.UTC(2026, 0, 14, 14, 15); // the report comes at 14:15, ten minutes after the pause began
const MINUTE_S = 60;
const clock = { ms: START_MS, now() { return new Date(this.ms); } };
const timesAt = () => { clock.ms = START_MS; return steadyTimes(clock, nearTime); };
const RESTING = {
  phase: 'resting', since_s: 10 * MINUTE_S, until_left_s: 50 * MINUTE_S, until_is: 'time limit', rest_left_s: 15 * MINUTE_S,
  reason: 'last burn', burn_minutes: 6, burn_ended_by: 'boiler', asks_c: 38.2, starts_at_c: 39, room_limit_c: 21.7,
};
const REST_ONLY = { ...RESTING, until_left_s: 15 * MINUTE_S, until_is: 'end of rest' };
const WAITING = { ...RESTING, phase: 'waiting', reason: 'low demand', rest_left_s: undefined };
const EARLIER = 'Earlier below 21.7 °C or when you raise the temperature. An open tap can delay the flame.';

test('Home: one line during a pause, with its latest end', () => {
  const shown = report => Object.values(pauseLine(report, timesAt()) ?? {});
  const burn = 'Burner protection · last burn 6 min. Heats earlier below 21.7°';
  assert.deepEqual(shown(RESTING), ['Heating rests till 15:05 at the latest', burn]);
  assert.deepEqual(shown(REST_ONLY), ['Heating rests till 14:30', burn]);
  assert.deepEqual(shown(WAITING), ['Heating waits till 15:05 at the latest', 'Burner protection · low demand, starts when more heat is needed']);
  assert.deepEqual(shown({ ...REST_ONLY, burn_minutes: 0, room_limit_c: undefined }), ['Heating rests till 14:30', 'Burner protection · last burn under 1 min']);
  for (const report of [undefined, {}, { phase: 'ready' }, { phase: 'stepped aside' }, { phase: 'new word', until_left_s: 60 }, { ...RESTING, until_left_s: 0 }]) {
    assert.equal(isPaused(report), false);
    assert.deepEqual(shown(report), []);
  }
});

test('Heating, "Now"', () => {
  const now = report => nowTexts(report, timesAt());
  const burn = 'Reason: the last burn lasted 6 min, the boiler stopped it.';
  assert.deepEqual(now(RESTING), ['Resting', `Since 14:05, until 15:05 at the latest. ${burn} The rest ends at 14:30, then heating starts as soon as the PID asks for 39 °C (now 38.2). ${EARLIER}`]);
  assert.deepEqual(now(REST_ONLY), ['Resting', `Since 14:05, until 14:30. ${burn} ${EARLIER}`]);
  assert.deepEqual(now(WAITING), ['Waiting', `Since 14:05, until 15:05 at the latest. Reason: the PID asks for 38.2 °C, heating starts at 39 °C. ${EARLIER}`]);
  assert.deepEqual(now({ phase: 'ready' }), ['Ready', 'Nothing is held back now.']);
  assert.deepEqual(now({ ...RESTING, until_left_s: 0 })[0], 'Ready', 'its time has run out');
  assert.deepEqual(now({ phase: 'stepped aside', since_s: 600, stepped_aside_because: 'boiler fault' }), ['Not acting', 'Since 14:05 heating works as without it. Reason: the boiler reports a fault.']);
  assert.deepEqual(now({ phase: 'stepped aside', since_s: 600, stepped_aside_because: 'Hybrid' }), ['Not acting', 'Since 14:05 heating works as without it. Reason: Hybrid protects the burner by itself.'], 'another algorithm is chosen on the page, but not saved');
  assert.deepEqual(now({ phase: 'stepped aside', since_s: 600, stepped_aside_because: 'room cools too fast', aside_left_s: 86400 - 600 }), ['Not acting', 'Since 14:05, until tomorrow 14:05, heating works as without it. Reason: this room cools too fast for pauses.']);
  assert.equal(now({ phase: 'stepped aside', since_s: 600, stepped_aside_because: 'room cools too fast' })[1], 'Since 14:05 heating works as without it. Reason: this room cools too fast for pauses.', 'without its end');
  assert.deepEqual(now({ phase: 'stepped aside', stepped_aside_because: 'new word' }), ['Not acting', 'Heating works as without it.'], 'a word that this page does not know is left out');
  assert.deepEqual(now({ ...REST_ONLY, since_s: undefined }), ['Resting', `Until 14:30. ${burn} ${EARLIER}`], 'only the missing time is left out');
  assert.deepEqual([now({ phase: 'new word' }), now(undefined)], [['', ''], ['', '']]);
});

test('a time once shown does not jump to and fro', () => {
  const timeAt = timesAt();
  const later = (seconds, left) => { clock.ms = START_MS + seconds * 1000; return timeAt('until', left); };
  assert.equal(later(0, 900), '14:30');
  assert.equal(later(8, 863), '14:30', '29 s earlier');
  assert.equal(later(16, 854), '14:30', '30 s earlier');
  assert.equal(later(24, 840), '14:29', '36 s earlier');
  assert.equal(later(24, 86400), 'tomorrow 14:15');
  assert.match(later(24, 2 * 86400), /16.*14:15$/, 'another day has its date');
});

test('the starts in the list do not jump to and fro, also while its lines move on', () => {
  clock.ms = START_MS;
  const startsOf = steadyStarts(clock, clockTime);
  const later = (ms, agosS) => { clock.ms = START_MS + ms; return startsOf(agosS); };
  assert.deepEqual(later(0, [600, 3600]), ['14:05', '13:15']);
  assert.deepEqual(later(8500, [609, 3609]), ['14:05', '13:15'], 'half a second before the full minute');
  assert.deepEqual(later(16000, [10, 617, 3617, undefined]), ['14:15', '14:05', '13:15', ''], 'a new one on top');
  assert.deepEqual(later(24000, [18, 700, 3625]), ['14:15', '14:03', '13:15'], 'more than 30 s');
});

test('the last 24 hours', () => {
  const day = { hours: 24, pauses: 5, paused_minutes: 96, heating_starts: 4, burn_average_minutes: 17 };
  const water = 'Starts for hot water are not counted here and cannot be reduced.';
  assert.deepEqual(dayTexts(day), ['Last 24 hours', '5 pauses · 96 min', `4 heating starts, 17 min each on average. ${water}`]);
  assert.deepEqual(dayTexts({ ...day, hours: 5, pauses: 1, heating_starts: 1 }), ['Last 5 hours', '1 pause · 96 min', `1 heating start, 17 min. ${water}`]);
  assert.deepEqual(dayTexts({ hours: 1, pauses: 0, paused_minutes: 0, heating_starts: 0 }), ['Last hour', '0 pauses · 0 min', `No heating starts. ${water}`]);
  assert.equal(dayTexts({ ...day, burn_average_minutes: 0 })[2], `4 heating starts, under 1 min each on average. ${water}`);
  assert.deepEqual(dayTexts({ hours: 24, heating_starts: 11, burn_average_minutes: 7 }), ['Last 24 hours', '', `11 heating starts, 7 min each on average. ${water}`], 'the protection is off: nothing about pauses');
  assert.deepEqual(dayTexts({ hours: 0, pauses: 0, paused_minutes: 0, heating_starts: 0 }), ['Last 24 hours', '', 'The first numbers come one hour after the start.']);
});

test('the list of the last pauses', () => {
  const start = '14:05';
  const burn = { held_minutes: 25, reason: 'last burn', burn_minutes: 6, burn_ended_by: 'boiler', end: 'rest over' };
  assert.deepEqual(eventTexts(burn, start), ['14:05 · 25 min', 'Burn of 6 min, stopped by the boiler', 'rest over']);
  assert.deepEqual(eventTexts({ ...burn, burn_ended_by: 'thermostat', end: 'room too cool' }, start).slice(1), ['Burn of 6 min, stopped by the thermostat', 'room too cool']);
  assert.deepEqual(eventTexts({ ...burn, reason: 'low demand', asks_c: 38.2, starts_at_c: 39, end: 'enough demand' }, start).slice(1), ['The PID asked for 38.2 °C, heating starts at 39 °C', 'enough heat needed']);
  assert.equal(eventTexts({ ...burn, end: 'stepped aside', case: 'boiler fault' }, start)[2], 'stepped aside: boiler fault');
  assert.deepEqual(eventTexts({ ...burn, reason: 'new', end: 'new' }, start).slice(1), ['', '']);
  assert.equal(eventTexts(burn, '')[0], '25 min', 'the time is missing');
});

test('warnings and the limits of the advanced settings', () => {
  assert.equal(hintText({ hint: 'no flame reported' }), 'Your boiler does not report its flame, so the burner protection cannot work.');
  assert.match(hintText({ hint: 'target raised often' }), /^The temperature is raised very often/);
  assert.deepEqual([hintText(undefined), hintText({}), hintText({ hint: 'new word' }), hintText({ hint: 'toString' })], ['', '', '', '']);
  assert.deepEqual([0, 10, 45].map(restFault), [null, null, null]);
  assert.deepEqual([9, 46, 12.5, NaN].map(restFault), Array(4).fill(BURNER.restRange));
  assert.deepEqual([0, 0.1, 0.5].map(limitFault), [null, null, null]);
  assert.deepEqual([0.05, 0.6, NaN].map(limitFault), Array(3).fill(BURNER.limitRange));
});
