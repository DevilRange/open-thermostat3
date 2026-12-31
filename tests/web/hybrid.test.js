// The Hybrid page: status texts, banners, profiles of Quick setup and the curve (spec 03e, 6.8 and 6.10).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { afterEach, test } from 'node:test';
import { curvePoints, flowAtOutside, yOf } from '../../firmware/web/js/curve-preview.js';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { firstChoices, looksLikeHeatPump, profile, stateBanner, statusTexts } from '../../firmware/web/js/hybrid-view.js';

const [GAS, OIL, HEAT_PUMP, HYBRID_PUMP] = [0, 1, 2, 3];
const [RADIATORS, UNDERFLOOR, MIXED, FAN_COILS] = [0, 1, 2, 3];
const RUNNING = {
  heatingAlgorithm: 3, active: true, ffAbsent: false, tset: 47.52, roomTemp: 20.4, roomSetpoint: 21, trim: 1.3, toutEff: 4.1, toutAtt: 5, tsetFF: 46.2, dutyPct: 62.4, dm: -12.6,
  burnerStarts: 1234, burnerHours: 567, capacityKw: 24, minModPct: 15, capMap: '0x0F', state: 'HEATING', kpiStarts24h: 9, kpiBurnMin24h: 312, kpiMeanBurnSec: 750, kpiRmsErrK: 0.24,
  kpiTretBelowPct: 81.6,
};
const asDelivered = { ...FIXES };
const text = (name, changes) => statusTexts({ ...RUNNING, ...changes })[name][0];

afterEach(() => Object.assign(FIXES, asDelivered));

test('state of the control and its banner', () => {
  const states = [
    [{}, 'Active', 'ok', null],
    [{ active: undefined }, 'Active', 'ok', null],
    [{ ffAbsent: true }, 'Active', 'ok', 'info'],
    [{ active: false }, 'Paused — manual override', 'fault', 'warning'],
    [{ active: false, heatingAlgorithm: 1 }, 'Off — Heating curve selected', 'fault', 'warning'],
    [{ active: false, heatingAlgorithm: 9 }, 'Off — PID selected', 'fault', 'warning'],
  ];
  for (const [changes, control, tone, banner] of states) {
    const state = { ...RUNNING, ...changes };
    assert.deepEqual(statusTexts(state).control, [control, tone]);
    assert.equal(stateBanner(state)?.tone ?? null, banner, control);
  }
});

test('the water target is hidden only while Hybrid does not run', () => {
  assert.equal(text('target', {}), '47.5 °C');
  assert.equal(text('target', { tset: 10 }), '10 °C');
  assert.equal(text('target', { active: undefined }), '47.5 °C');
  assert.equal(text('target', { active: false }), '–');
});

test('flags stand in a row, without any the state is normal', () => {
  assert.deepEqual(statusTexts(RUNNING).status, ['Normal', 'ok']);
  assert.deepEqual(statusTexts({ ...RUNNING, openWindow: true, coasting: true }).status, ['Coasting down (setback) · Open window detected', 'manual']);
});

test('figures that are not known: a dash, in the original partly 0 (B94)', () => {
  const unknown = { dutyPct: null, dm: null, kpiMeanBurnSec: null, kpiTretBelowPct: null };
  assert.equal(text('average', {}), '12.5 min');
  FIXES.showUnknownAsDash = true;
  for (const name of ['average', 'condensing']) assert.equal(text(name, unknown), '–', name);
  assert.equal(text('duty', unknown), '– · – K·min');
  FIXES.showUnknownAsDash = false;
  assert.deepEqual(['average', 'condensing', 'duty'].map(name => text(name, unknown)), ['0 min', '0%', '0% · 0 K·min']);
});

test('burner starts and hours that the boiler never sent are a dash, and 0 is a number', () => {
  assert.equal(text('starts', {}), '1234 · 567 h');
  assert.equal(text('starts', { burnerStarts: null, burnerHours: null }), '–');
  assert.equal(text('starts', { burnerStarts: 1234, burnerHours: null }), '1234 · – h');
  assert.equal(text('starts', { burnerStarts: 0, burnerHours: 0 }), '0 · 0 h');
});

test('the hint about a heat pump: only while running, with an outside value and another type chosen', () => {
  const state = { ...RUNNING, hpLikely: true };
  for (const type of [GAS, OIL]) assert.ok(looksLikeHeatPump(state, type));
  for (const type of [HEAT_PUMP, HYBRID_PUMP]) assert.ok(!looksLikeHeatPump(state, type));
  for (const change of [{ active: false }, { hpLikely: false }, { ffAbsent: true }]) assert.ok(!looksLikeHeatPump({ ...state, ...change }, GAS));
});

test('profiles: the smaller value counts, for times the larger one', () => {
  assert.deepEqual(profile(GAS, RADIATORS, 0), {
    applType: 0, minBurnSec: 180, minOffSec: 300, maxCyclesH: 6, dmRelease: 30, rampLimit: 2, condTarget: 52, boilerFloor: 0,
    emitExp: 1.3, flowAtDesign: 60, trimAuth: 10, kpBase: 3, emitterCap: 0, maxPreheatMin: 180, bldTimeConstH: 15,
  });
  assert.deepEqual(profile(HYBRID_PUMP, UNDERFLOOR, 2), {
    applType: 3, minBurnSec: 600, minOffSec: 600, maxCyclesH: 3, dmRelease: 60, rampLimit: 0.5, condTarget: 50, boilerFloor: 0,
    emitExp: 1.1, flowAtDesign: 40, trimAuth: 5, kpBase: 2, emitterCap: 50, maxPreheatMin: 300, bldTimeConstH: 40,
  });
  const { minBurnSec, rampLimit, condTarget, boilerFloor } = profile(OIL, UNDERFLOOR, 1);
  assert.deepEqual({ minBurnSec, rampLimit, condTarget, boilerFloor }, { minBurnSec: 300, rampLimit: 1, condTarget: 0, boilerFloor: 50 }, 'no condensing guard stays none');
  const { flowAtDesign, trimAuth, kpBase, maxPreheatMin } = profile(HEAT_PUMP, FAN_COILS, 1);
  assert.deepEqual({ flowAtDesign, trimAuth, kpBase, maxPreheatMin }, { flowAtDesign: 45, trimAuth: 5, kpBase: 2, maxPreheatMin: 300 });
});

test('what Quick setup shows at first', () => {
  const choices = (applType, emitExp, bldTimeConstH) => Object.values(firstChoices({ applType, emitExp, bldTimeConstH }));
  assert.deepEqual(choices(HEAT_PUMP, 1.3, 18), [HEAT_PUMP, RADIATORS, 0]);
  assert.deepEqual(choices(GAS, 1.25, 19), [GAS, MIXED, 1]);
  assert.deepEqual(choices(OIL, 1.12, 30), [OIL, UNDERFLOOR, 1]);
  assert.deepEqual(choices(GAS, 1, 31), [GAS, FAN_COILS, 2]);
});

test("the curve is the one of the control: the vectors that core/ is tested with", () => {
  const { fields, rows } = JSON.parse(readFileSync(new URL('../../specs/vectors/04-stages.json', import.meta.url))).data.curve;
  assert.equal(fields.join(), 'sp,f1,f2,flowAtDesign,learnedFlow,emitExp,result');
  const numberOf = text => new DataView(Uint32Array.of(parseInt(text, 16)).buffer).getFloat32(0, true); // "41a80000=21.0"
  let compared = 0;
  for (const row of rows) {
    const [room, first, second, set, learned, exponent, expected] = row.map(numberOf);
    const outside = 2 * first - second; // hybrid_outside.cpp, current_c
    if (exponent <= 0.5 || !Number.isFinite(expected)) continue; // the page takes 1 to 1.4
    const flow = flowAtOutside({ room, flowAtDesign: Number.isNaN(learned) ? set : learned, exponent }, outside);
    assert.ok(Math.abs(flow - expected) < 0.001, `${row}: ${flow}`);
    compared += 1;
  }
  assert.ok(compared > 100, `${compared} of ${rows.length}`);
});

test('the curve meets the design flow at -10 °C and the room without a difference', () => {
  const flowAt = (settings, outside) => curvePoints(settings).find(([at]) => at === outside)[1];
  const settings = { room: 20, flowAtDesign: 60, exponent: 1.3 };
  assert.equal(curvePoints(settings).length, 41);
  assert.deepEqual([yOf(20), yOf(90), yOf(97).toFixed(1)], [136, 10, '-2.6'], 'goes on above the drawing');
  assert.equal(flowAt(settings, 20), 20);
  assert.equal(flowAt(settings, -10), 60);
  assert.ok(Math.abs(flowAt(settings, 5) - (20 + 40 * 0.5 ** (1 / 1.3))) < 1e-9);
  assert.equal(flowAt(settings, -20), flowAt(settings, -16), 'not beyond a load of 1.2');
  assert.equal(flowAt({ ...settings, flowAtDesign: 22 }, -10), 25, 'at least 5 K above the room');
});
