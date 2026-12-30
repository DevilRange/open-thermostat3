// Target and limits of the dial in each mode (spec 03e, 4).
import assert from 'node:assert/strict';
import { afterEach, test } from 'node:test';
import { DialTargets, waterLimits } from '../../firmware/web/js/dial-targets.js';
import { FIXES } from '../../firmware/web/js/fixes.js';

const ROOM = { min: 5, max: 30, step: 0.5 };
const FLOW = { min: 10, max: 80, step: 0.5 };
const first = () => new DialTargets({ room: { limits: ROOM, target: 5 }, manual: { limits: FLOW, target: 60 } });
const heating = (target = 21) => {
  const targets = first();
  targets.receive({ mode: 'heat', limits: ROOM, target }, 0);
  return targets;
};

afterEach(() => { FIXES.targetOfEachMode = FIXES.waterRangeOfBoiler = true; });

test('at a limit or with the same value there is nothing to send', () => {
  assert.equal(heating(30).stepTo(30.5), null);
  assert.equal(heating(5).stepTo(4.5), null);
  assert.equal(heating(21).stepTo(21), null);
  assert.equal(heating(21).stepTo(21.5), 21.5);
  assert.equal(heating(29.8).stepTo(30.3), 30);
});

test('a target outside the limits is used as the limit', () => {
  assert.equal(heating(35).target, 30);
  assert.equal(heating(2).target, 5);
  assert.equal(heating(35).stepTo(30.5), null);
  const water = new DialTargets({ room: { limits: { min: 30, max: 80, step: 1 }, target: 55 } });
  assert.equal(water.target, 55);
  water.receive({ mode: 'water', target: 99 }, 0);
  assert.equal(water.target, 80);
  water.receive({ target: '-5' }, 0);
  assert.equal(water.target, 30);
});

test('hot water: the range of the boiler, 30 to 80 without a usable one (B146)', () => {
  const ends = message => { const { min, max, step } = waterLimits(message); return [min, max, step]; };
  assert.deepEqual(ends({ w_min: 40, w_max: 55 }), [40, 55, 1]);
  for (const useless of [{}, { w_min: 40 }, { w_max: 55 }, { w_min: null, w_max: 55 }, { w_min: 'nan', w_max: 'nan' }, { w_min: 55, w_max: 40 }, { w_min: 0, w_max: 0 }]) {
    assert.deepEqual(ends(useless), [30, 80, 1], JSON.stringify(useless));
  }
  FIXES.waterRangeOfBoiler = false;
  assert.deepEqual(ends({ w_min: 40, w_max: 55 }), [30, 80, 1], 'as the original');
});

test('a narrower range holds the target back only as long as it lasts', () => {
  const water = new DialTargets({ room: { limits: waterLimits({}), target: 55 } });
  water.receive({ mode: 'water', limits: waterLimits({ w_min: 40, w_max: 55 }), target: '60.0' }, 0);
  assert.deepEqual([water.target, water.held(70), water.stepTo(56)], [55, 55, null]);
  assert.equal(water.stepTo(54), 54);
  water.receive({ limits: waterLimits({}) }, 0);
  assert.equal(water.target, 60, 'the stored setting has not changed');
});

test('first change to manual: a water temperature, never the room target', () => {
  const targets = heating();
  targets.mode = 'manual';
  assert.deepEqual([targets.target, targets.limits, targets.stepTo(60.5)], [60, FLOW, 60.5]);
  targets.receive({ mode: 'manual', limits: { min: 10, max: 56, step: 0.5 }, target: 48 }, 0);
  assert.deepEqual([targets.target, targets.limits.max], [48, 56]);
  targets.mode = 'heat';
  assert.deepEqual([targets.target, targets.limits], [21, ROOM], 'the limits of manual are kept apart');
});

test('a target is known only after the thermostat has told it in this mode (B126)', () => {
  const targets = heating();
  assert.equal(targets.isKnown, true);
  targets.change(21.5, 1000);
  targets.mode = 'manual';
  assert.equal(targets.isKnown, false);
  targets.receive({ mode: 'manual', target: 'nan' }, 1100);
  assert.equal(targets.isKnown, false);
  targets.receive({ mode: 'manual', target: 50 }, 1200);
  assert.deepEqual([targets.isKnown, targets.target], [true, 50], 'the change of the room target 0.2 s ago does not hold it back');
  targets.receive({ mode: 'heat', target: 21 }, 1300);
  assert.deepEqual([targets.isKnown, targets.target], [true, 21.5], 'the own newer one counts');
  targets.receive({ mode: 'heat', target: 21 }, 3500);
  assert.equal(targets.target, 21);
});

test('as the original: any own change holds back the target of every mode for 2.5 s, its limits not', () => {
  FIXES.targetOfEachMode = false;
  const targets = heating();
  targets.change(22, 1000);
  targets.mode = 'manual';
  targets.receive({ mode: 'manual', limits: { min: 20, max: 70, step: 1 }, target: 48 }, 1500);
  assert.deepEqual([targets.target, targets.limits.min], [60, 20]);
  targets.receive({ mode: 'heat', target: 21 }, 3499);
  assert.equal(targets.target, 22);
  targets.receive({ mode: 'heat', target: 21 }, 3500);
  assert.equal(targets.target, 21);
});

test('heat and cool: the own last target, else the last one of the room', () => {
  const targets = heating(21);
  targets.mode = 'cool';
  assert.equal(targets.target, 21);
  targets.change(24, 0);
  targets.mode = 'heat';
  assert.equal(targets.target, 21);
  targets.mode = 'cool';
  assert.equal(targets.target, 24);
});

test('an unknown target changes nothing', () => {
  const targets = heating(21);
  for (const target of ['nan', null, undefined, '']) targets.receive({ mode: 'heat', target }, 9999);
  assert.equal(targets.target, 21);
});
