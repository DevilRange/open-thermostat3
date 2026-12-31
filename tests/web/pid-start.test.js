// The start values of the PID on the page (docs/design-decisions.md, 89): the same as in the core, and the floor that nobody has set follows CH max.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { FormState } from '../../firmware/web/js/form-state.js';
import { START_PID, startFloor, startFloorFollower } from '../../firmware/web/js/pid-start.js';

const PID = 0;
const HYBRID = 3;

test('the values of the page are those of the core', () => {
  const header = readFileSync(new URL('../../core/include/ot3/settings.h', import.meta.url), 'utf8');
  const inCore = Object.fromEntries([...header.matchAll(/float kStart(\w+) = ([\d.]+)F;/g)].map(([, name, value]) => [name, Number(value)]));
  assert.deepEqual(inCore, { Kp: START_PID.pidKp, Ki: START_PID.pidKi, FloorC: START_PID.pidFloor });
});

test('the floor that CH max leaves room for: 25, less, or none', () => {
  for (const [chMax, floor] of [[0, 25], [10, 25], [NaN, 25], [80, 25], [30, 25], [29.5, 24.5], [28.3, 23], [28, 23], [15, 10], [14.5, 0], [11, 0]]) assert.equal(startFloor(chMax), floor, `${chMax}`);
});

function page(loaded) {
  const fields = ['pidFloor', 'chMax'].map(name => ({ name, kind: 'number' })).concat({ name: 'heatingAlgorithm', kind: 'choice' });
  const form = new FormState(fields, { pidFloor: 25, chMax: 0, heatingAlgorithm: PID, ...loaded });
  const follow = startFloorFollower(form, now => now.value('heatingAlgorithm') === PID);
  let isLowered = false;
  form.onChange(() => { isLowered = follow(); });
  const set = changes => {
    form.set(changes);
    return [form.number('pidFloor'), isLowered];
  };
  return { form, set };
}

test('a floor that nobody has set goes down with CH max and comes back with it', () => {
  const { form, set } = page({});
  assert.deepEqual(set({ chMax: 2 }), [25, false], 'the first digit of 28');
  assert.deepEqual(set({ chMax: 28 }), [23, true]);
  assert.deepEqual(form.requests(), [{ address: '/save-config', body: { pidFloor: 23, chMax: 28 } }]);
  assert.deepEqual(set({ chMax: 12 }), [0, true]);
  assert.deepEqual(set({ chMax: 45 }), [25, false]);
  assert.deepEqual(form.changedNames, ['chMax']);
  set({ chMax: 28 });
  form.discard();
  assert.equal(form.number('pidFloor'), 25);
  assert.deepEqual(form.changedNames, []);
});

test('it also goes down when the PID is chosen with a low CH max, and not without the PID', () => {
  const { set } = page({ heatingAlgorithm: HYBRID, chMax: 28 });
  assert.deepEqual(set({ chMax: 27 }), [25, false]);
  assert.deepEqual(set({ heatingAlgorithm: PID }), [22, true]);
});

test('a floor that somebody has set stays as it is', () => {
  const chosen = page({ pidFloor: 37 });
  assert.deepEqual(chosen.set({ chMax: 28 }), [37, false], 'the page refuses it with a reason');
  const typed = page({});
  typed.set({ pidFloor: 26 });
  assert.deepEqual(typed.set({ chMax: 28 }), [26, false]);
  const saved = page({});
  saved.set({ chMax: 28 });
  saved.form.accept();
  assert.deepEqual(saved.set({ chMax: 0 }), [23, false], 'once saved, the lower one is a choice');
  const alone = page({ chMax: 28 });
  assert.deepEqual(alone.set({ pidFloor: 24 }), [24, false], 'CH max was not changed here');
});
