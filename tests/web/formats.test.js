// Numbers and times (spec 03e, 5.5 and 6.1).
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { test } from 'node:test';
import { clockTime, endTime, n1, oneDecimal, timeLeft, toNumber, whole } from '../../firmware/web/js/formats.js';
import { HOME } from '../../firmware/web/js/texts.js';

const NOW = new Date(Date.UTC(2026, 0, 14, 18, 20, 10)); // as HouseClock gives times
const inSeconds = seconds => NOW.getTime() / 1000 + seconds;

test('n1 shows one decimal only if there is one', () => {
  const cases = [[21, '21'], ['21.0', '21'], [4.2, '4.2'], [4.25, '4.3'], [-0.04, '0'], [-0.25, '-0.2'], [20.45, '20.5'], [0, '0'], [-3.4, '-3.4'], [45.4, '45.4']];
  for (const [value, text] of cases) assert.equal(n1(value), text, String(value));
});

test('no number is an n-dash', () => {
  for (const value of [null, undefined, '', 'nan', NaN, Infinity]) {
    assert.equal(n1(value), '–');
    assert.equal(whole(value), '–');
  }
});

test('toNumber keeps zero and does not take nothing for zero', () => {
  assert.equal(toNumber(0), 0);
  assert.equal(toNumber('0'), 0);
  assert.ok(Number.isNaN(toNumber(null)));
  assert.ok(Number.isNaN(toNumber('')));
});

test('the dial always shows one decimal, the flame a whole number', () => {
  assert.equal(oneDecimal('21'), '21.0');
  assert.equal(oneDecimal(20.45), '20.5');
  assert.equal(oneDecimal(-0.25), '-0.2');
  assert.equal(whole(45.4), '45');
  assert.equal(whole(45.5), '46');
});

test('clock and end of a hold', () => {
  assert.equal(clockTime(new Date(Date.UTC(2026, 0, 14, 6, 5))), '06:05');
  assert.equal(endTime(new Date(inSeconds(42 * 60) * 1000), NOW), '19:02');
  assert.notEqual(endTime(new Date(inSeconds(365 * 86400) * 1000), NOW), '18:20', 'same day of another year is another day');
});

test('end of a hold on another day, in the order of the language', () => {
  const formats = new URL('../../firmware/web/js/formats.js', import.meta.url);
  const program = `import { endTime } from '${formats}'; console.log(endTime(new Date('2026-01-15T14:20Z'), new Date('2026-01-14T00:00Z')))`;
  const cases = { en_US: 'Jan 15, 14:20', en_GB: '15 Jan, 14:20', de_DE: '15. Jan., 14:20', ro_RO: '15 ian., 14:20' };
  for (const [language, text] of Object.entries(cases)) {
    const shown = execFileSync(process.execPath, ['--input-type=module', '-e', program], { env: { ...process.env, LC_ALL: `${language}.UTF-8` } });
    assert.equal(String(shown).trim(), text, language);
  }
});

test('remaining time', () => {
  const left = seconds => timeLeft(inSeconds(seconds), NOW.getTime() / 1000, HOME.holdLeft);
  const cases = [[-1, 'ending…'], [0, 'ending…'], [5, '1 min left'], [42 * 60, '42 min left'], [90 * 60 - 1, '90 min left'], [90 * 60, '2 h left'],
    [5 * 3600, '5 h left'], [48 * 3600 - 1, '48 h left'], [48 * 3600, '2 d left'], [6 * 86400, '6 d left']];
  for (const [seconds, text] of cases) assert.equal(left(seconds), text, `${seconds} s`);
  assert.equal(timeLeft(0, NOW.getTime() / 1000, HOME.holdLeft), 'On');
});
