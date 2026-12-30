// The line on Home about our own settings that are in use again (docs/features/F11-moving-in-and-back.md, B2).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { labelsOf, namesInUse, notSavedText } from '../../firmware/web/js/extras.js';

test('settings that were not saved have the words of the page', () => {
  assert.equal(labelsOf(['schedule', 'chMax', 'tz', 'tzId', 'modLevel', 'newSetting']), 'schedule, CH setpoint max, time zone, Max modulation, newSetting');
});

test('settings in use again are named with what matters', () => {
  for (const [settings, expected] of [
    [{ pidFloor: 37, burnerProt: 2, bpRest: 20 }, 'PID floor 37 °C, burner protection'],
    [{ pidFloor: 37.5 }, 'PID floor 37.5 °C'],
    [{ boostDelta: 1.5 }, 'Boost +1.5 °C for 60 min'],
    [{ boostMinutes: 90, sensorFallback: true }, 'fallback to the built-in sensor, Boost +2 °C for 90 min'],
    [{ exhaustOther: true }, 'exhaust temperature converted'],
    [{ burnerProt: 2, bpRest: 20, bpLimit: 0.3 }, 'burner protection'],
    [{ bpRest: 20 }, ''],
    [{ openWindowEn: false }, 'open window detection off'],
    [{ newSetting: 1 }, 'newSetting'],
  ]) assert.equal(namesInUse(settings), expected);
});

test('what was not saved: the network has a sentence of its own', () => {
  const wifi = 'Not saved: Wi-Fi network. After a restart the thermostat may not join it. Choose it again on the WiFi page of its screen.';
  assert.equal(notSavedText(['dhwSp']), 'Not saved: hot water target. After a restart the old value is back.');
  assert.equal(notSavedText(['wifi']), wifi);
  assert.equal(notSavedText(['schedule', 'wifi']), `Not saved: schedule. After a restart the old value is back. If the storage is full, a shorter schedule helps. ${wifi}`);
  assert.equal(notSavedText([]), '');
});
