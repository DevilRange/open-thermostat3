// The heating curve and the words of the Heating page (spec 03e, 6.4 and 6.10).
import assert from 'node:assert/strict';
import { afterEach, test } from 'node:test';
import { dotAt, flowAt, flowAtY, limitsOf, linePoints, moveHandle, outsideAtX, placeAfterKey, shownPlaces, xOf, yOf } from '../../firmware/web/js/curve-geometry.js';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { asksForFloor, demandTexts, designFlow, floorFault, floorInUse, outsideOf, sourceHint, sourceValue } from '../../firmware/web/js/heating-view.js';
import { outsideText } from '../../firmware/web/js/outside-view.js';

const CURVE = { offset: 54, slope: -1.2 };
const LIMITS = limitsOf(30, 65);
const FREE = limitsOf(0, 0);
afterEach(() => { FIXES.keepCurveAtLimits = FIXES.tellOutsideInUse = FIXES.showOutsideInUse = FIXES.tellFloorInUse = true; });

test('places in the drawing', () => {
  assert.deepEqual([xOf(20), xOf(-30), xOf(-5)], [26, 312, 169]);
  assert.deepEqual([yOf(20), yOf(80), yOf(50)], [172, 8, 90]);
  assert.equal(flowAtY(90), 50);
  assert.equal(outsideAtX(169), -5);
  assert.deepEqual(dotAt(40, 95), { x: 26, y: 8 }, 'held inside');
});

test('limits: 0 means none, and the drawing has its own', () => {
  assert.deepEqual(limitsOf(0, 0), { low: 20, high: 80 });
  assert.deepEqual(limitsOf(NaN, NaN), { low: 20, high: 80 });
  assert.deepEqual(limitsOf(30, 65), { low: 30, high: 65 });
  assert.deepEqual(limitsOf(10, 90), { low: 20, high: 80 });
  assert.equal(flowAt(-25, CURVE, LIMITS), 65);
  assert.equal(flowAt(15, CURVE, LIMITS), 36);
});

test('the line has a point for every degree', () => {
  const points = linePoints(CURVE, LIMITS);
  assert.equal(points.length, 51);
  assert.deepEqual(points[0], [26, yOf(30)]);
  assert.deepEqual(points.at(-1), [312, yOf(65)]);
});

const START = { warm: 15, cold: -25 };
/** The line after one key press on a handle, from the places where the handles are shown. */
function press(name, key, { curve = CURVE, limits = LIMITS, places = START } = {}) {
  const shown = shownPlaces(places, curve, limits);
  return moveHandle(name, placeAfterKey(key, shown[name], curve, limits), shown, curve, limits);
}

test('corrected: a handle stands where the line meets a limit (B104)', () => {
  assert.deepEqual(shownPlaces(START, CURVE, FREE), { warm: 15, cold: (80 - 54) / -1.2 });
  assert.deepEqual(shownPlaces(START, CURVE, LIMITS), { warm: 15, cold: 11 / -1.2 });
  assert.deepEqual(shownPlaces(START, CURVE, limitsOf(45, 65)), { warm: 7.5, cold: 11 / -1.2 });
  assert.deepEqual(shownPlaces({ warm: 5, cold: -5 }, CURVE, LIMITS), { warm: 5, cold: -5 }, 'a place of its own further inside stays');
  assert.deepEqual(shownPlaces(START, CURVE, limitsOf(50, 50.5)), START, 'too close together');
  for (const slope of [0, 1]) assert.deepEqual(shownPlaces(START, { offset: 54, slope }, LIMITS), START, 'no falling line');
});

test('corrected: one press up or down', () => {
  assert.deepEqual(press('warm', 'ArrowUp').curve, { offset: 54.4, slope: -1.16 });
  assert.deepEqual(press('cold', 'ArrowUp').curve, CURVE, 'above the limit nothing changes');
  assert.deepEqual(press('cold', 'ArrowDown').curve, { offset: 53.4, slope: -1.16 });
});

test('corrected: sideways by whole degrees, 5 K apart, places are kept', () => {
  const line = { offset: 50, slope: -1 };
  const warmer = press('warm', 'ArrowLeft', { curve: line, limits: FREE });
  assert.deepEqual([warmer.places, warmer.curve], [{ warm: 16, cold: -25 }, { offset: 50.6, slope: -0.98 }]);
  assert.equal(press('warm', 'ArrowRight', { curve: line, limits: FREE }).places.warm, 14);
  assert.equal(press('warm', 'ArrowLeft', { curve: line, limits: FREE, places: { warm: 20, cold: -25 } }).places.warm, 20, 'the edge');
  assert.equal(press('cold', 'ArrowRight', { curve: line, limits: FREE, places: { warm: 15, cold: -30 } }).places.cold, -30, 'the edge');
  assert.equal(press('cold', 'ArrowLeft', { curve: line, limits: FREE, places: { warm: 5, cold: 0 } }).places.cold, 0, '5 K from the other');
  assert.equal(press('cold', 'ArrowLeft').places.cold, -8, 'from -9.2 to a whole degree');
});

test('corrected: the line never rises, whatever the height under the finger', () => {
  const line = { offset: 50, slope: -1 };
  const level = (...move) => {
    const { offset, slope } = moveHandle(...move, START, line, FREE).curve;
    assert.equal(Math.abs(slope), 0);
    return offset;
  };
  assert.equal(level('warm', { outside: 15, flow: 79 }), 75);
  assert.equal(level('cold', { outside: -25, flow: 21 }), 35);
  assert.deepEqual(moveHandle('cold', { outside: -25, flow: 99 }, START, line, LIMITS).curve, { offset: 46.3, slope: -0.75 }, 'held at CH max');
});

test('halves are rounded up, as in the original', () => {
  for (const fixed of [true, false]) {
    FIXES.keepCurveAtLimits = fixed;
    assert.deepEqual(press('warm', 'ArrowDown', { limits: limitsOf(0, 0), curve: { offset: 50, slope: -0.8 } }).curve, { offset: 49.4, slope: -0.82 });
  }
  assert.deepEqual(press('warm', 'ArrowDown', { limits: FREE }).curve, { offset: 51.9, slope: -1.12 }, 'offset 54, slope -1.2, no limits, as the original');
});

test('as the original: only up and down; at a limit the line loses its slope', () => {
  FIXES.keepCurveAtLimits = false;
  assert.deepEqual(shownPlaces({ warm: 5, cold: -5 }, CURVE, LIMITS), START);
  for (const key of ['ArrowUp', 'ArrowRight']) {
    assert.deepEqual(press('warm', key).curve, { offset: 47.5, slope: -0.7 }, key);
    assert.deepEqual(press('cold', key).curve, { offset: 47.3, slope: -0.75 }, key);
  }
  for (const key of ['ArrowDown', 'ArrowLeft']) assert.deepEqual(press('cold', key).curve, { offset: 46.5, slope: -0.7 }, key);
  assert.deepEqual(moveHandle('warm', { outside: 3, flow: 40 }, START, { offset: 50, slope: -1 }, FREE).curve, { offset: 53.1, slope: -0.87 });
});

test('other keys do nothing', () => {
  for (const fixed of [true, false]) {
    FIXES.keepCurveAtLimits = fixed;
    for (const key of ['Home', 'End', 'PageUp', 'PageDown', 'Enter', ' ', 'a']) assert.equal(placeAfterKey(key, 15, CURVE, LIMITS), null, key);
  }
});

test('water: wanted or not', () => {
  assert.deepEqual(demandTexts({ chTarget: 47.5, chTemp: 46.8 }), ['47.5 °C', 'Boiler water now 46.8° · heating']);
  assert.deepEqual(demandTexts({ chTarget: 10.5, chTemp: 41.3 }), ['none', 'Boiler water now 41.3° · satisfied / off']);
  assert.deepEqual(demandTexts({ chTarget: null, chTemp: null }), ['none', 'Boiler water now –° · satisfied / off']);
});

test('outside temperature of each source; 0 is a value', () => {
  const live = { onewireTemp: 1, onewireConnected: true, outsideOtTemp: 0, mqttOutTemp: 3, mqttOutConnected: true, weatherapiTemp: null, weatherapiConnected: true,
    openWeatherMapTemp: 5.25, openWeatherMapConnected: true };
  assert.deepEqual([0, 1, 2, 4, 5, 6].map(source => outsideOf(source, live)), [1, 0, 3, null, 5.25, 0]);
  assert.deepEqual([0, 2, 5].map(source => outsideOf(source, { onewireTemp: 7.1, mqttOutTemp: 3, openWeatherMapTemp: 5 })), [null, null, null], 'an old value of a silent source');
  assert.equal(sourceHint(4), 'WeatherAPI.com');
  assert.equal(outsideOf(6, null), null);
  assert.deepEqual([sourceValue(1, live), sourceValue(4, live), sourceValue(5, live)], ['0°C', 'No data', '5.3°C']);
});

test('a source that is not in the list never looks like the wired sensor (decision 65)', () => {
  const live = { onewireTemp: 7.1, onewireConnected: true, outsideTemp: null };
  const shown = (source, values) => [sourceHint(source), sourceValue(source, values)];
  assert.deepEqual(shown(3, { ...live, outsideOtTemp: 4 }), ['OpenTherm ID27 (auto)', 'No data'], 'the boiler has a value, but it is not in use');
  assert.deepEqual(shown(3, { ...live, outsideTemp: 0 }), ['OpenTherm ID27 (auto)', '0°C']);
  assert.deepEqual(shown(3, null), ['OpenTherm ID27 (auto)', 'No data']);
  assert.deepEqual(shown(9, live), ['Unknown source', 'No data']);
  FIXES.tellOutsideInUse = false;
  assert.deepEqual([3, 9].map(source => shown(source, live)), [['OneWire probe', '7.1°C'], ['OneWire probe', '7.1°C']], 'as the original');
});

test("the boiler's sensor in use: what the control makes of it, not what the boiler sends (B11)", () => {
  const noSensor = { outsideOtTemp: 0, outsideTemp: null };
  for (const source of [1, 6]) {
    for (const stored of [1, 6]) assert.equal(sourceValue(source, noSensor, stored), 'No data');
    assert.equal(sourceValue(source, { outsideOtTemp: 0, outsideTemp: 0 }, source), '0°C', 'a boiler with a sensor');
    assert.equal(sourceValue(source, { outsideOtTemp: 4, outsideTemp: 7.1 }, 0), '4°C', 'another source is in use');
    assert.equal(sourceValue(source, noSensor), '0°C', 'just saved');
  }
  FIXES.showOutsideInUse = false;
  assert.equal(sourceValue(6, noSensor, 6), '0°C', 'as the original');
});

test('PID floor in use, while it is not the stored one (F10)', () => {
  assert.equal(floorInUse(50, 40), 'In use: 40 °C. CH setpoint max or the boiler allows no more.');
  assert.equal(floorInUse(37.5, 35), 'In use: 35 °C. CH setpoint max or the boiler allows no more.');
  assert.equal(floorInUse(15, 0), 'Not in use: CH setpoint max or the boiler leaves no room for it.');
  for (const [stored, inUse] of [[50, 50], [0, 0], [10, 0], [50, undefined], [50, null]]) assert.equal(floorInUse(stored, inUse), null, `${stored}, ${inUse}`);
  FIXES.tellFloorInUse = false;
  assert.equal(floorInUse(50, 40), null);
});

test('what the curve works with while its source has no value (3c-9)', () => {
  const text = (curveOutsideState, curveOutsideTemp, source = 2) => outsideText({ curveOutsideState, curveOutsideTemp }, source);
  assert.equal(text('live', 4.2), null);
  assert.equal(text(undefined, undefined), null, 'a firmware that does not say it');
  assert.equal(text('last', 4.52), 'No new outside temperature. Heating goes on with the last value, 4.5 °C.');
  assert.equal(text('assumed', 0), 'Outside temperature unknown. Heating goes on as at 0 °C.');
  assert.equal(text('none', null), 'Waiting for the first outside temperature.');
  for (const boiler of [1, 6]) {
    const afterRestart = 'After a power cut or a restart, heating stays off until the boiler sends a value again.';
    assert.match(text('none', null, boiler), /heating stays off until it is back\.$/);
    assert.equal(text('last', 4.52, boiler), `No new outside temperature. Heating goes on with the last value, 4.5 °C. ${afterRestart}`);
    assert.equal(text('assumed', 0, boiler), `Outside temperature unknown. Heating goes on as at 0 °C. ${afterRestart}`);
    assert.equal(text('live', 4.2, boiler), null);
  }
});

test('PID floor: 0, or from 10 to 5 below CH max; no limit at 0 and up to 10 (F10)', () => {
  for (const [floor, chMax] of [[0, 45], [0, 12], [10, 0], [60, 0], [40, 45], [10, 15], [39.5, 44.5], [60, 10]]) assert.equal(floorFault(floor, chMax), null, `${floor}, ${chMax}`);
  assert.equal(floorFault(9.5, 0), 'Enter 0 for none, or at least 10');
  assert.equal(floorFault(40.5, 45), 'At most 40 °C: it has to be 5 °C or more below CH setpoint max (45 °C)');
  assert.equal(floorFault(10, 14), 'With CH setpoint max at 14 °C only 0 is possible');
  assert.equal(floorFault(61, 0), 'At most 60 °C');
  assert.equal(floorFault(61, 80), 'At most 60 °C');
});

test('CH min may have been the PID floor from 10 on, while none is set (F11)', () => {
  assert.deepEqual([[0, 37], [0, 10], [0, 9.5], [0, 0], [30, 37]].map(([floor, chMin]) => asksForFloor(floor, chMin)), [true, true, false, false, false]);
});

test('design flow of Hybrid from a curve', () => {
  assert.equal(designFlow(54, -1.2), 66);
  assert.equal(designFlow(80, -3), 85);
  assert.equal(designFlow(20, -0.1), 28);
});
