// Next point of the schedule and the words on Home (spec 03e, 6.1).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { countedEnd, holdButtonLine, holdOf, holdStatus, limitsOf, nextLine, openThermStatus, roomSensorStatus, setpointStatus, waterLine } from '../../firmware/web/js/home-view.js';
import { nextChange, toldChange } from '../../firmware/web/js/schedule-times.js';

const at = (hours, minutes, seconds = 0) => new Date(Date.UTC(2026, 0, 14, hours, minutes, seconds)); // as HouseClock gives times
const WEDNESDAY = at(18, 20, 10);
const CLOCK = { now: () => WEDNESDAY, at: unixS => new Date(unixS * 1000) };
const DAY = [{ t: '22:30', v: 16 }, { t: '06:30', v: 21 }]; // not sorted on purpose

test('next point: today, sorted, later than this minute', () => {
  assert.deepEqual(nextChange({ we: DAY }, WEDNESDAY), { time: '22:30', target: 16, daysAhead: 0, weekday: 3 });
  assert.equal(nextChange({ we: DAY }, at(6, 29, 59)).time, '06:30');
  assert.equal(nextChange({ we: DAY }, at(6, 30, 0)).time, '22:30', 'the present minute does not count');
});

test('next point: tomorrow, across the week end, a week later, none', () => {
  assert.equal(nextChange({ th: DAY }, WEDNESDAY).daysAhead, 1);
  assert.equal(nextChange({ th: DAY }, WEDNESDAY).time, '06:30');
  assert.deepEqual(nextChange({ mo: DAY }, WEDNESDAY), { time: '06:30', target: 21, daysAhead: 5, weekday: 1 });
  assert.equal(nextChange({ we: DAY }, at(23, 0)).daysAhead, 7);
  assert.equal(nextChange({}, WEDNESDAY), null);
  assert.equal(nextChange({ we: [], th: [] }, WEDNESDAY), null);
});

test('line below the dial', () => {
  const line = (schedule, hold = null, mode = 'heat') => nextLine({ mode, hold, schedule }, CLOCK, WEDNESDAY / 1000);
  assert.equal(line({ we: DAY }), 'Auto · 16° at 22:30');
  assert.equal(line({ th: [{ t: '06:30', v: 21.5 }] }), 'Auto · 21.5° at 06:30 tomorrow');
  assert.equal(line({ fr: DAY }), 'Auto · 21° at 06:30 Friday');
  assert.equal(line(null), '');
  assert.equal(line({ we: DAY }, null, 'manual'), '');
  const until = WEDNESDAY.getTime() / 1000 + 42 * 60;
  assert.equal(line({ we: DAY }, { mode: 'boost', target: 23, until }), 'Boost · 23° until 19:02');
  assert.equal(line({ we: DAY }, { mode: 'away', target: 16, until: 0 }), 'Away · 16° until cancelled');
});

test('the point the thermostat waits for counts, not the text of the schedule (B176)', () => {
  const line = (status, schedule = { we: DAY }) => nextLine({ mode: 'heat', hold: null, schedule, status }, CLOCK, WEDNESDAY / 1000);
  const [date, time] = WEDNESDAY.toISOString().split(/[T.]/);
  const told = (days, at, value = 19.5) => ({ nextPointTime: `${new Date(Date.parse(date) + days * 86400000).toISOString().slice(0, 10)} ${at}:00`, nextPointSetpoint: value });
  assert.ok(time > '07:05' && time < '20:00');
  assert.equal(line(told(0, '20:15')), 'Auto · 19.5° at 20:15');
  assert.equal(line(told(1, '00:00')), 'Auto · 19.5° at 00:00 tomorrow');
  assert.equal(line(told(2, '07:05')), 'Auto · 19.5° at 07:05 Friday');
  assert.equal(line(told(7, '07:05')), 'Auto · 19.5° at 07:05 Wednesday');
  assert.equal(line(told(0, '20:15'), null), 'Auto · 19.5° at 20:15', 'switched on elsewhere: the schedule was read earlier');
  assert.equal(line(told(0, '07:05')), 'Auto · 19.5° at 07:05', 'just over, until the next answer');
  assert.equal(line({ nextPointTime: null, nextPointSetpoint: null }), '', 'no point, or no clock');
  for (const status of [null, undefined, {}, { nextPointSetpoint: 19.5 }]) assert.equal(line(status), 'Auto · 16° at 22:30', 'it does not say: the search of the page');
  FIXES.nameThePointOfTheControl = false;
  assert.equal(toldChange(told(0, '20:15'), WEDNESDAY), undefined);
  assert.equal(line(told(0, '20:15')), 'Auto · 16° at 22:30', 'as the original');
});

test('hold: message, button and row', () => {
  assert.equal(holdOf({ holdMode: 'off' }), null);
  assert.equal(holdOf({}), null);
  assert.equal(holdOf(null), null);
  const until = WEDNESDAY.getTime() / 1000 + 42 * 60;
  const boost = holdOf({ holdMode: 'boost', holdSetpoint: 23, holdUntil: until });
  assert.deepEqual(boost, { mode: 'boost', target: 23, until, countedUntil: undefined });
  const running = { message: { holdMode: 'boost', holdUntil: until }, nowS: WEDNESDAY / 1000 };
  assert.equal(holdButtonLine('boost', running), '42 min left');
  assert.equal(holdButtonLine('away', running), '16°');
  assert.deepEqual(holdStatus(boost, CLOCK, WEDNESDAY / 1000), ['Boost 23° · until 19:02', 'heat']);
  assert.deepEqual(holdStatus({ mode: 'vacation', target: 10, until: 0 }, CLOCK, WEDNESDAY / 1000), ['Vacation 10° · On', 'water']);
});

test('a hold of a thermostat without the time: only how long it still lasts (B37)', () => {
  const nowS = WEDNESDAY / 1000;
  const end = countedEnd({ holdUntil: 0, holdLeft: 42 * 60 }, nowS);
  assert.equal(end, nowS + 42 * 60);
  const message = { holdMode: 'boost', holdSetpoint: 23, holdUntil: 0, countedUntil: end };
  const said = atS => [holdButtonLine('boost', { message, nowS: atS }), holdStatus(holdOf(message), CLOCK, atS)[0], nextLine({ mode: 'heat', hold: holdOf(message) }, CLOCK, atS)];
  assert.deepEqual(said(nowS), ['42 min left', 'Boost 23° · 42 min left', 'Boost · 23° · 42 min left']);
  assert.deepEqual(said(nowS + 600), ['32 min left', 'Boost 23° · 32 min left', 'Boost · 23° · 32 min left'], 'it counts down without a new message');
  assert.deepEqual(said(end), ['ending…', 'Boost 23° · ending…', 'Boost · 23° · ending…']);
  const without = [{ holdUntil: 0 }, { holdUntil: nowS + 60, holdLeft: 60 }, { holdUntil: 0, holdLeft: null }, { holdUntil: 0, holdLeft: '60' }];
  for (const other of without) assert.equal(countedEnd(other, nowS), undefined, JSON.stringify(other));
  FIXES.tellTimeLeftWithoutClock = false;
  assert.equal(countedEnd({ holdUntil: 0, holdLeft: 60 }, nowS), undefined);
  FIXES.tellTimeLeftWithoutClock = true;
});

test('Boost says what it will do (F07)', () => {
  const line = (boost, message = {}) => holdButtonLine('boost', { message: { c_max: 30, c_target: '21.0', ...message }, boost });
  assert.equal(line(), '+2° · 1 h');
  assert.equal(line({ warmerK: 1.5, minutes: 45 }), '+1.5° · 45 min');
  assert.equal(line({ warmerK: 3, minutes: 90 }), '+3° · 1 h 30 min');
  assert.equal(line({ warmerK: 3, minutes: 720 }, { c_target: 29 }), '+1° · 12 h', 'cut by the limit of the room');
  assert.equal(line({ warmerK: 3, minutes: 60 }, { c_target: 30 }), '+0° · 1 h');
  assert.equal(line({ warmerK: 3, minutes: 60 }, { c_target: 29, holdMode: 'away' }), '+3° · 1 h', 'counts from the target before the other hold');
  assert.equal(line({ warmerK: 3, minutes: 60 }, { c_target: undefined }), '+3° · 1 h');
  FIXES.configurableBoost = false;
  assert.equal(line({ warmerK: 3, minutes: 90 }), '+2° · 1 h', 'the original has one Boost');
  FIXES.configurableBoost = true;
});

test('status rows', () => {
  assert.deepEqual(openThermStatus({ otStatus: 'OK' }), ['OK', 'ok']);
  assert.deepEqual(openThermStatus({ otStatus: 'No connection' }), ['No connection', 'fault']);
  assert.deepEqual(roomSensorStatus({ sensorType: 'BuiltIn', sensorState: 'OK' }), ['BuiltIn', 'ok']);
  assert.deepEqual(roomSensorStatus({ sensorType: 'MQTT', sensorState: 'WARNING' }), ['MQTT · WARNING', 'fault']);
  const cases = [[0, 47.5, 'PID · 47.5°'], [1, 10, 'Weather curve · off'], [2, 10.1, 'Constant · 10.1°'], [3, null, 'Hybrid · off'], [undefined, 48, '48°']];
  for (const [algorithm, target, text] of cases) assert.equal(setpointStatus(algorithm, target), text);
});

test('limits of the dial: all three or none', () => {
  assert.deepEqual(limitsOf({ c_min: 5, c_max: 30, c_step: '0.5' }), { min: 5, max: 30, step: 0.5 });
  for (const missing of [{}, { c_min: 5, c_max: 30 }, { c_min: null, c_max: 30, c_step: '0.5' }]) assert.equal(limitsOf(missing), undefined);
});

test('link to the hot water', () => {
  assert.equal(waterLine({ w_mode: 'off', w_action: 'heating', w_target: '60.0' }), 'Off');
  assert.equal(waterLine({ w_mode: 'water', w_action: 'idle', w_target: '60.0' }), 'On · 60°');
  assert.equal(waterLine({ w_mode: 'water', w_action: 'heating', w_target: '60.5' }), 'Heating · 60.5°');
  assert.equal(waterLine({ w_mode: 'water', w_action: 'idle', w_target: 'nan' }), 'On · –°');
});

test('link to the hot water: the target inside the range of the boiler, as its dial (B146)', () => {
  const line = message => waterLine({ w_mode: 'water', w_action: 'idle', ...message });
  assert.equal(line({ w_target: '60.0', w_min: 40, w_max: 55 }), 'On · 55°');
  assert.equal(line({ w_target: '35.0', w_min: 40, w_max: 55 }), 'On · 40°');
  assert.equal(line({ w_target: '50.0', w_min: 40, w_max: 55 }), 'On · 50°');
  FIXES.waterRangeOfBoiler = false;
  assert.equal(line({ w_target: '60.0', w_min: 40, w_max: 55 }), 'On · 60°');
  assert.equal(line({ w_target: '99.0' }), 'On · 99°');
  FIXES.waterRangeOfBoiler = true;
});
