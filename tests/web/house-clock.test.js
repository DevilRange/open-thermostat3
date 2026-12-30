// The time in the house for somebody in another time zone (B95).
import assert from 'node:assert/strict';
import { afterEach, test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { HouseClock } from '../../firmware/web/js/house-clock.js';

process.env.TZ = 'Asia/Tokyo';
const NOW = Date.UTC(2026, 0, 14, 17, 20, 10); // 18:20:10 in Amsterdam, 02:20:10 of the next day in Tokyo
const shown = date => date.toISOString().slice(0, 19);

function clockAfter(text, nowMs = NOW) {
  const clock = new HouseClock();
  clock.read(text, nowMs);
  return clock;
}

afterEach(() => { FIXES.useThermostatClock = true; });

test('with date and time of the thermostat the zone of the house counts', () => {
  for (const text of ['2026-01-14 18:20:10', '2026-01-14T18:20:10']) {
    const clock = clockAfter(text);
    assert.equal(shown(clock.now(NOW + 60000)), '2026-01-14T18:21:10');
    assert.equal(shown(clock.at(NOW / 1000 + 3600)), '2026-01-14T19:20:10');
  }
});

test('a clock that is some minutes wrong shifts now, not the end of a hold', () => {
  const clock = clockAfter('2026-01-14 18:25:10');
  assert.equal(shown(clock.now(NOW)), '2026-01-14T18:25:10');
  assert.equal(shown(clock.at(NOW / 1000)), '2026-01-14T18:20:10');
  assert.equal(shown(clockAfter('2026-01-14 23:05:10').at(NOW / 1000)), '2026-01-14T23:05:10', 'Nepal, 5:45 h');
});

test('without a date, or with the fix switched off, the zone of this device counts', () => {
  for (const text of ['18:20:10', '--:--:--', '', undefined]) assert.equal(shown(clockAfter(text).now(NOW)), '2026-01-15T02:20:10', String(text));
  FIXES.useThermostatClock = false;
  assert.equal(shown(clockAfter('2026-01-14 18:20:10').at(NOW / 1000)), '2026-01-15T02:20:10');
});
