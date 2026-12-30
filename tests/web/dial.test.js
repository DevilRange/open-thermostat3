// Geometry and words of the dial (spec 03e, 4).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { angleOf, fractionOf, markStep, markValues, pointAt, ringPath, snap, valueAfterKey, valueAt } from '../../firmware/web/js/dial-geometry.js';
import { describeDial, sliderName } from '../../firmware/web/js/dial-view.js';

const ROOM = { min: 5, max: 30, step: 0.5 };
const near = (actual, expected) => assert.ok(Math.abs(actual - expected) < 1e-9, `${actual} instead of ${expected}`);

test('angles and places', () => {
  assert.equal(angleOf(5, ROOM), 225);
  assert.equal(angleOf(17.5, ROOM), 360);
  assert.equal(angleOf(30, ROOM), 495);
  assert.equal(fractionOf(99, ROOM), 1);
  assert.equal(fractionOf(-5, ROOM), 0);
  assert.equal(fractionOf(5, { min: 5, max: 5 }), 0);
  const top = pointAt(360, 100);
  near(top.x, 120);
  near(top.y, 20);
  const right = pointAt(90, 100);
  near(right.x, 220);
  near(right.y, 120);
  assert.equal(ringPath(), 'M49.29 190.71A100 100 0 1 1 190.71 190.71');
});

test('marks', () => {
  const steps = [[25, 5], [70, 10], [46, 10], [6, 1], [8.9, 1], [9, 2], [17.9, 2], [18, 5], [41.9, 5], [42, 10], [60, 10], [0.6, 0.1]];
  for (const [span, step] of steps) near(markStep(span), step);
  assert.deepEqual(markValues(ROOM), [5, 10, 15, 20, 25, 30]);
  assert.deepEqual(markValues({ min: 10, max: 56 }), [10, 20, 30, 40, 50]);
  assert.deepEqual(markValues({ min: 20, max: 20 }), []);
});

test('steps are counted from the minimum', () => {
  assert.equal(snap(21.3, ROOM), 21.5);
  assert.equal(snap(21.2, ROOM), 21);
  assert.equal(snap(40, ROOM), 30);
  assert.equal(snap(0, ROOM), 5);
  assert.equal(snap(20.9, { min: 5.2, max: 30, step: 0.5 }), 20.7);
  assert.equal(snap(20.16, { min: 5, max: 30, step: 0.1 }), 20.2);
});

test('value at a place; in the gap the nearer end', () => {
  assert.equal(valueAt(120, 20, ROOM), 17.5);
  assert.equal(valueAt(20, 120, ROOM), 9);
  assert.equal(valueAt(220, 120, ROOM), 26);
  assert.equal(valueAt(119, 230, ROOM), 5);
  assert.equal(valueAt(121, 230, ROOM), 30);
});

test('keys', () => {
  const cases = [['ArrowUp', 21.5], ['ArrowRight', 21.5], ['ArrowDown', 20.5], ['ArrowLeft', 20.5], ['PageUp', 23.5], ['PageDown', 18.5], ['Home', 5], ['End', 30], ['a', null], ['toString', null]];
  for (const [key, value] of cases) assert.equal(valueAfterKey(key, 21, ROOM), value, key);
  assert.equal(valueAfterKey('ArrowUp', 30, ROOM), 30);
});

test('words: before the first message, off, locked', () => {
  const waiting = describeDial({ mode: null });
  assert.deepEqual([waiting.label, waiting.value, waiting.status, waiting.spoken, waiting.waiting], ['Thermostat', '—', 'Connecting…', 'No data, connecting', true]);
  const off = describeDial({ mode: 'off', action: 'off', target: 21, current: '20.4', error: 'Sensor error' });
  assert.deepEqual([off.label, off.value, off.now, off.status, off.tone, off.live, off.degree, off.spoken], ['Off', 'Off', 'Now 20.4°', '', 'idle', false, false, 'Off']);
  const locked = describeDial({ mode: 'heat', action: 'heating', target: 21, current: 20, locked: true });
  assert.deepEqual([locked.value, locked.status, locked.tone, locked.live, locked.spoken], ['—', 'Offline', 'idle', false, 'Locked, offline']);
});

test('words: every mode, idle and busy', () => {
  const words = state => {
    const view = describeDial(state);
    return [view.label, view.value, view.now, view.status, view.tone, view.spoken];
  };
  const base = { target: 21, current: '20.4', source: ' · BT', error: '' };
  assert.deepEqual(words({ ...base, mode: 'heat', action: 'idle' }), ['Heating', '21.0', 'Now 20.4° · BT', 'Idle', 'heat', 'Target 21.0 degrees']);
  assert.deepEqual(words({ ...base, mode: 'heat', action: 'heating' }), ['Heating', '21.0', 'Now 20.4° · BT', 'Heating', 'heat', 'Target 21.0 degrees, heating']);
  assert.deepEqual(words({ ...base, mode: 'cool', action: 'cooling' }).slice(3), ['Cooling', 'water', 'Target 21.0 degrees'], 'cooling is not said');
  assert.deepEqual(words({ ...base, mode: 'manual', action: 'heating', target: 48, current: 41.3 }), ['Boiler', '48.0', 'Flow 41.3°', 'Heating · manual', 'manual', 'Boiler flow 48.0 degrees, heating']);
  assert.deepEqual(words({ ...base, mode: 'manual', action: 'idle', current: 'nan' }).slice(2, 4), ['Flow setpoint', 'Manual']);
  assert.deepEqual(words({ ...base, mode: 'water', action: 'heating', source: '' }).slice(3, 5), ['Heating water', 'water']);
  assert.deepEqual(words({ ...base, mode: 'heat', action: '', error: 'OT conn loss' }).slice(4), ['danger', 'Target 21.0 degrees, OT conn loss']);
  assert.equal(words({ ...base, mode: 'heat', action: 'heating', error: 'Sensor error' })[5], 'Target 21.0 degrees, heating, Sensor error');
  assert.equal(describeDial({ ...base, mode: 'heat', current: 'nan' }).now, '');
});

test('an action counts only in a mode that it fits', () => {
  const shown = (mode, action) => {
    const view = describeDial({ mode, action, target: 21, current: 20, modulation: 0.45 });
    return [view.status, view.statusIcon, view.glow];
  };
  assert.deepEqual(shown('manual', 'cooling'), ['Manual', '', 0]);
  assert.deepEqual(shown('cool', 'heating'), ['Idle', '', 0]);
  assert.deepEqual(shown('heat', 'cooling'), ['Idle', '', 0]);
  assert.deepEqual(shown('water', 'cooling'), ['Idle', '', 0]);
  assert.deepEqual(shown('cool', 'cooling'), ['Cooling', 'cooling', 0.5]);
});

test('glow', () => {
  const glow = state => describeDial({ target: 21, current: 20, modulation: 0.45, ...state }).glow;
  assert.equal(glow({ mode: 'heat', action: 'heating' }), 0.45);
  assert.equal(glow({ mode: 'heat', action: 'idle' }), 0);
  assert.equal(glow({ mode: 'cool', action: 'cooling' }), 0.5);
  assert.equal(glow({ mode: 'off', action: 'heating' }), 0);
  assert.equal(describeDial({ mode: 'water', action: 'heating', target: 60, current: 50 }).glow, 0);
});

test('name of the ring', () => {
  assert.equal(sliderName('manual', ['heat', 'manual', 'off']), 'Boiler flow temperature');
  assert.equal(sliderName('off', ['heat', 'manual', 'off']), 'Heating temperature');
  assert.equal(sliderName('off', ['water', 'off']), 'Hot water temperature');
  assert.equal(sliderName(null, []), 'Heating temperature');
});
