// The points of a week on the Schedule page (spec 03e, 6.3) and the table of time zones.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { afterEach, test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { timeZones } from '../../firmware/web/js/time-zones.js';
import { DAYS, addPoint, changePoint, copyDay, deletePoint, freeTime, isTaken, limitedTarget, readWeek, sortDay } from '../../firmware/web/js/week.js';

const WEEK = readWeek('{"mo":[{"t":"17:00","v":21.5},{"t":"06:30","v":21}],"su":[{"t":"09:00","v":20,"x":1}]}');
const EMPTY = Object.fromEntries(DAYS.map(day => [day, []]));
const asDelivered = { ...FIXES };

afterEach(() => Object.assign(FIXES, asDelivered));

test('days and points that are none: the same rows as on the screen (decision 69)', () => {
  const count = days => DAYS.map(day => readWeek(JSON.stringify(days))[day].length).join('');
  const point = { t: '07:00', v: 20 };
  assert.equal(count({ mo: JSON.stringify([point]), tu: point, we: [JSON.stringify(point), ['07:00', 20], null, 7] }), '0000000');
  assert.equal(count({ mo: [{ t: '25:00', v: 18 }, { v: 20 }, { t: '', v: 20 }, { t: 7, v: 20 }, { t: '08:00', v: '19' }, {}] }), '6000000');
  // The same text as in tests/device/cases/screen_schedule_test.cpp.
  const shared = `{"mo":[{"v":17},{"t":"25:00","v":1},{"t":"07:00"},{"t":"06:00","v":"21"},"{t:'1:00',v:1}",[1],{"t":7,"v":2},{"t":"05:00","v":18}]}`;
  assert.equal(readWeek(shared).mo.length, 6);
});

test('a stored week: every day present, sorted by time, only time and value', () => {
  assert.deepEqual(Object.keys(WEEK), ['mo', 'tu', 'we', 'th', 'fr', 'sa', 'su']);
  assert.deepEqual(WEEK, { ...EMPTY, mo: [{ t: '06:30', v: 21 }, { t: '17:00', v: 21.5 }], su: [{ t: '09:00', v: 20 }] });
});

test('points without a time or value stay, without a time at the end', () => {
  assert.deepEqual(readWeek('{"mo":[{"v":20},{"t":"06:30"}]}').mo, [{ t: '06:30' }, { v: 20 }]);
});

test('unreadable parts of a stored week count as empty', () => {
  for (const text of ['', '{}', 'no JSON', 'null', '[]', undefined, '{"mo":5,"tu":[null,7]}']) assert.deepEqual(readWeek(text), EMPTY, text);
});

test('adding and deleting keep the order, a changed point its place; the old week stays as it was', () => {
  const before = structuredClone(WEEK);
  const noon = { t: '12:00', v: 18 };
  assert.deepEqual(addPoint(WEEK, 'mo', noon).mo.map(point => point.t), ['06:30', '12:00', '17:00']);
  assert.deepEqual(addPoint(WEEK, 'tu', noon).tu, [noon]);
  const later = changePoint(WEEK, 'mo', 0, { t: '18:00' });
  assert.deepEqual(later.mo, [{ t: '18:00', v: 21 }, { t: '17:00', v: 21.5 }]);
  assert.deepEqual(sortDay(later, 'mo').mo, [{ t: '17:00', v: 21.5 }, { t: '18:00', v: 21 }]);
  assert.deepEqual(sortDay(later, 'su'), later);
  assert.deepEqual(changePoint(WEEK, 'mo', 1, { v: 22 }).mo, [{ t: '06:30', v: 21 }, { t: '17:00', v: 22 }]);
  assert.deepEqual(deletePoint(WEEK, 'mo', 0).mo, [{ t: '17:00', v: 21.5 }]);
  assert.deepEqual(WEEK, before);
});

test('a time is taken by any other point of the day, not by the point itself', () => {
  assert.equal(isTaken(WEEK.mo, '17:00'), true);
  assert.equal(isTaken(WEEK.mo, '17:00', 1), false);
  assert.equal(isTaken(WEEK.mo, '17:00', 0), true);
  assert.equal(isTaken(WEEK.mo, '17:30'), false);
});

test('a copied day replaces the points of the chosen days and nothing else', () => {
  const copied = copyDay(WEEK, 'mo', ['mo', 'th', 'su']);
  assert.deepEqual(copied, { ...WEEK, th: WEEK.mo, su: WEEK.mo });
  assert.deepEqual(copyDay(WEEK, 'mo', []), WEEK);
});

test('free time: 06:00 or the next half hour without a point, past midnight if need be', () => {
  const at = (...times) => times.map(t => ({ t, v: 20 }));
  assert.equal(freeTime([]), '06:00');
  assert.equal(freeTime(at('06:30')), '06:00');
  assert.equal(freeTime(at('06:00', '06:30', '07:30')), '07:00');
  const all = Array.from({ length: 48 }, (_, half) => `${String(half >> 1).padStart(2, '0')}:${half % 2 ? '30' : '00'}`);
  assert.equal(freeTime(at(...all.filter(time => time !== '05:30'))), '05:30');
  assert.equal(freeTime(at(...all)), '06:00');
});

test('time zones as the original: names, rules and order of posix_tz_db, only Kiev is called Kyiv', () => {
  FIXES.currentTimeZones = false;
  const source = JSON.parse(readFileSync(new URL('../../third_party/posix_tz_db/zones.json', import.meta.url), 'utf8'));
  const wanted = Object.entries(source).map(([name, rule]) => ({ name: name === 'Europe/Kiev' ? 'Europe/Kyiv' : name, rule }));
  assert.deepEqual(timeZones(), wanted);
  assert.equal(wanted.length, 461);
  assert.equal(wanted[353 - 1].name, 'Europe/Amsterdam'); // the thermostat's default number is 353
});

test('time zones: same names and numbers, newer rules only where tzdata has changed (B99)', () => {
  const current = timeZones();
  FIXES.currentTimeZones = false;
  const old = timeZones();
  assert.deepEqual(current.map(zone => zone.name), old.map(zone => zone.name));
  const changed = current.filter(({ rule }, index) => rule !== old[index].rule);
  assert.equal(changed.length, 19);
  assert.deepEqual(changed[0], { name: 'Africa/Cairo', rule: 'EET-2EEST,M4.5.5/0,M10.5.4/24' });
  for (const { name, rule } of current) assert.doesNotMatch(rule, /\/-/, name); // the thermostat cannot read a negative time
});

test('a target outside the room limits counts as the limit', () => {
  const limits = { lowest: 16, highest: 22 };
  assert.deepEqual([15.5, 16, 19, 22, 22.5].map(target => limitedTarget(target, limits)), [16, null, null, null, 22]);
  assert.equal(limitedTarget(23, { lowest: 22, highest: 16 }), 22); // the wrong way round, as the thermostat takes them
  for (const unknown of [null, undefined, NaN]) assert.equal(limitedTarget(unknown, limits), null);
  assert.equal(limitedTarget(30, null), null);
  assert.equal(limitedTarget(30, { lowest: undefined, highest: 22 }), null);
});
