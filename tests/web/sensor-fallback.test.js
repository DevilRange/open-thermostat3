// Notices about a room sensor that has failed (F01), a thermometer that repeats itself (F12) and a start without some parts after repeated crashes (decision 68).
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { FIXES } from '../../firmware/web/js/fixes.js';
import { fallbackText, reducedText, repeatsText } from '../../firmware/web/js/sensor-fallback.js';

const reduced = time => `The thermostat has crashed several times. Bluetooth, MQTT and weather are off for up to ${time}; then it tries again.`;
const MEASURES = ' The built-in sensor measures the room.';
const FAILED = 'The room sensor has failed. The built-in sensor has stood in for 14 min.';

test('time left: minutes, from 90 on in hours, never less than it is', () => {
  for (const [reducedMin, time] of [[1, '1 min'], [42, '42 min'], [60, '60 min'], [89, '89 min'], [90, '2 h'], [120, '2 h'], [121, '3 h'], [360, '6 h']]) {
    assert.equal(reducedText({ reducedStart: true, reducedMin }), reduced(time));
  }
});

test('nothing in a full start', () => {
  for (const status of [{}, { reducedStart: false, reducedMin: 5 }, { reducedStart: true }, { reducedStart: '<b>', reducedMin: 5 }]) assert.equal(reducedText(status), '');
});

test('a sensor that was left out has not failed; one that failed by itself has its own notice', () => {
  const start = { reducedStart: true, reducedMin: 42 };
  for (const [status, first, second] of [
    [{ ...start, sensorType: 'Bluetooth', roomFallbackMin: 14 }, reduced('42 min') + MEASURES, ''],
    [{ ...start, sensorType: 'MQTT', roomFallbackMin: 0 }, reduced('42 min') + MEASURES, ''],
    [{ ...start, sensorType: 'MQTT' }, reduced('42 min'), ''],
    [{ ...start, sensorType: 'BuiltIn' }, reduced('42 min'), ''],
    [{ ...start, sensorType: 'External', roomFallbackMin: 14 }, reduced('42 min'), FAILED],
    [{ sensorType: 'Bluetooth', roomFallbackMin: 14 }, '', FAILED],
  ]) assert.deepEqual([reducedText(status), fallbackText(status)], [first, second], JSON.stringify(status));
});

test('a thermometer that repeats itself, only if the thermostat says so', () => {
  const text = 'The thermometer repeats the same values. Its sensor may be broken: take the battery out and put it in again.';
  const texts = () => [{ thermometerRepeats: true }, { thermometerRepeats: false }, { thermometerRepeats: 'true' }, {}].map(repeatsText);
  assert.deepEqual(texts(), [text, '', '', '']);
  FIXES.tellRepeatingThermometer = false;
  assert.deepEqual(texts(), ['', '', '', '']);
  FIXES.tellRepeatingThermometer = true;
});
