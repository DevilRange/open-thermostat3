// What the question before the vendor's firmware says (docs/features/F11-moving-in-and-back.md, B3).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { lossesOf } from '../../firmware/web/js/way-back.js';

const DEFAULTS = { heatingAlgorithm: 0, chMin: 0, pidFloor: 0, sensorFallback: false, boostDelta: 2, boostMinutes: 60 };
const FLOOR = 'PID floor 37 °C is not known there: PID can ask for less.';
const SET_CH_MIN = 'Set CH min there if your boiler needs a lowest temperature. From 10 °C on, PID then goes on heating in a warm room too.';

test('only what is in use is named', () => {
  for (const [changes, expected] of [
    [{}, []],
    [{ pidFloor: null }, []],
    [{ pidFloor: 37 }, [FLOOR, SET_CH_MIN]],
    [{ pidFloor: 37, chMin: 5 }, [FLOOR, SET_CH_MIN]],
    [{ pidFloor: 37, chMin: 30 }, [FLOOR]],
    [{ pidFloor: 25 }, ['PID floor 25 °C is not known there: PID can ask for less.']], // the start value, which nobody has set (decision 89)
    [{ pidFloor: 25.5 }, ['PID floor 25.5 °C is not known there: PID can ask for less.', SET_CH_MIN]],
    [{ pidFloor: 37, heatingAlgorithm: 1 }, []],
    [{ sensorFallback: true, burnerProt: 2 }, ['Burner protection ends.', 'Fallback to the built-in sensor ends.']],
    [{ exhaustOther: true }, ['The exhaust temperature is no longer converted.']],
    [{ exhaustOther: false }, []],
    [{ boostDelta: 1.5 }, ['Boost is +2 °C for 1 hour again.']],
    [{ boostMinutes: 90 }, ['Boost is +2 °C for 1 hour again.']],
    [{ heatingAlgorithm: 3, openWindowEn: false }, ['Hybrid’s open window detection is on again.']],
    [{ heatingAlgorithm: 3, openWindowEn: true }, []],
    [{ heatingAlgorithm: 0, openWindowEn: false }, []],
  ]) assert.deepEqual(lossesOf({ ...DEFAULTS, ...changes }), expected, JSON.stringify(changes));
  assert.deepEqual(lossesOf({}), [], 'the settings could not be read');
});
