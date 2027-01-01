// The status rows of the page System (spec 03e, 6.7).
import assert from 'node:assert/strict';
import { afterEach, test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { duration } from '../../firmware/web/js/formats.js';
import { STATUS_ROWS, needsExhaustSwitch, showsBuiltIn, showsChip, showsChipRestarts } from '../../firmware/web/js/system-status.js';

const { device, sensor, boiler } = STATUS_ROWS;

test('the reason of the last restart as the thermostat sends it', () => {
  assert.deepEqual(device.restart({ restartReason: 'Watchdog: task main at 0x42012345' }), ['Watchdog: task main at 0x42012345']);
});

afterEach(() => { FIXES.showUnknownAsDash = true; });

test('uptime', () => {
  const texts = { 273900: '3 d 4 h', 86400: '1 d 0 h', 86399: '23 h 59 min', 14700: '4 h 5 min', 3599: '59 min', 60: '1 min', 59: '59 s', 0: '0 s' };
  for (const [seconds, text] of Object.entries(texts)) assert.equal(duration(Number(seconds)), text);
});

test('signal: ok above -70 dBm; the field is missing without a connection', () => {
  assert.deepEqual(device.wifi({ wifiRssi: -69 }), ['-69 dBm', 'ok']);
  assert.deepEqual(device.wifi({ wifiRssi: -70 }), ['-70 dBm', 'idle']);
  assert.deepEqual(device.wifi({}), ['– dBm', 'idle']);
});

test('memory: a fault below 20 KB', () => {
  const memory = memFreeSmallest => device.memory({ memFreeTotal: 112, memFreeSmallest, memFrag: '39%' });
  assert.deepEqual(memory(20), ['112 KB · low 20 KB · frag 39%', '']);
  assert.deepEqual(memory(19), ['112 KB · low 19 KB · frag 39%', 'fault']);
});

test('sensor: tones, names, battery', () => {
  assert.deepEqual(['OK', 'Waiting...', 'WARNING', 'FAILED'].map(sensorState => sensor.state({ sensorState })[1]), ['ok', 'idle', 'fault', 'fault']);
  assert.deepEqual(['BuiltIn', 'MQTT'].map(sensorType => sensor.source({ sensorType })[0]), ['Built-in', 'MQTT']);
  const batteries = ['2820mV; 77%', '2820mV', '77%', '--']; // the original has no form for one value alone
  assert.deepEqual(batteries.map(bleSensorBatt => sensor.bleBattery({ bleSensorBatt })[0]), ['2820 mV · 77%', '2820 mV', '77%', '--']);
  assert.deepEqual(['', undefined].map(bleSensorBatt => sensor.bleBattery({ bleSensorBatt })[0]), ['–', '–']);
  const seen = [3, 59, 88, 5400].map(sensorLastSeen => sensor.lastReading({ sensorState: 'OK', sensorLastSeen })[0]);
  assert.deepEqual(seen, ['3 s ago', '59 s ago', '1 min ago', '1 h 30 min ago']);
});

test('an exhaust temperature in the other format is shown with the way to its switch (F02)', () => {
  const status = { exhaustTemperature: 14080, exhaustNeedsSwitch: 1 };
  assert.deepEqual([status, {}, { exhaustTemperature: 14080 }].map(needsExhaustSwitch), [true, false, false]);
  assert.match(STATUS_ROWS.boiler.exhaust(status)[0], /^14080, sent in another format\. “Convert exhaust temperature” corrects it: Connectivity/);
});

test('the built-in sensor beside another one, only while there is a value (F04)', () => {
  assert.deepEqual([23.38, 0, -0.04].map(SensorInt => sensor.builtIn({ SensorInt })), [['23.4°C'], ['0°C'], ['0°C']]);
  assert.deepEqual([{ SensorInt: 0 }, {}, { SensorInt: null }].map(showsBuiltIn), [true, false, false]);
  FIXES.showBuiltInSensor = false;
  assert.equal(showsBuiltIn({ SensorInt: 23.38 }), false);
  FIXES.showBuiltInSensor = true;
});

test('what the STM32 says about itself, and that it has said nothing (F15)', () => {
  const told = { chipProgram: 2, chipBoard: 0, chipCpu: 1, chipUptimeRaw: 90000 };
  const silent = { chipProgram: null, chipBoard: null, chipCpu: null, chipUptimeRaw: null };
  assert.deepEqual([boiler.chip(told), boiler.chip(silent)], [['Program 2 · board 0'], ['No answer']]);
  assert.deepEqual([told, silent, {}].map(showsChip), [true, true, false]);
  FIXES.showChip = false;
  assert.equal(showsChip(told), false);
  FIXES.showChip = true;
});

test('the co-processor while it is silent, and how often it was restarted (F13)', () => {
  const told = (chipSilent, chipRestarts, chipRestartedAgo = null) => ({ chipSilent, chipRestarts, chipRestartedAgo });
  const [healthy, silent, first, third, back] = [told(false, 0), told(true, 0), told(true, 1, 50), told(true, 3, 125), told(false, 4, 90000)];
  assert.deepEqual([healthy, silent, first, third, back, {}].map(showsChipRestarts), [false, true, true, true, true, false]);
  assert.deepEqual([silent, first, third, back].map(boiler.chipRestarts), [
    ['It does not answer.', 'fault'],
    ['It does not answer. Restarted once, 50 s ago.', 'fault'],
    ['It does not answer. Restarted 3 times, last 2 min ago. Unplug the thermostat for 10 seconds.', 'fault'],
    ['Restarted 4 times, last 1 d 1 h ago.', ''],
  ]);
  FIXES.showChipRestarts = false;
  assert.equal(showsChipRestarts(third), false);
  FIXES.showChipRestarts = true;
});

test('storage that cannot be read is a fault (B144); without a colour in the original', () => {
  const both = () => ['OK', 'FAILED'].map(nvsStatus => device.storage({ nvsStatus }));
  assert.deepEqual(both(), [['OK', ''], ['FAILED', 'fault']]);
  FIXES.tellClosedStorage = false;
  assert.deepEqual(both(), [['OK', ''], ['FAILED', '']]);
  FIXES.tellClosedStorage = true;
});

test('a fault code is marked only while the boiler reports a fault', () => {
  assert.deepEqual(boiler.faultCode({ faultCode: 133, otStatus: 'Fault' }), ['133', 'fault']);
  assert.deepEqual(boiler.faultCode({ faultCode: 255, otStatus: 'OK' }), ['255', '']);
  assert.deepEqual(boiler.faultCode({ faultCode: 0, otStatus: 'Fault' }), ['0', '']);
});

test('what the thermostat does not know is a dash (B94)', () => {
  const never = { sensorState: 'Waiting...', sensorLastSeen: 0 };
  assert.deepEqual([boiler.boilerMax({ boilerMax: 0 })[0], sensor.lastReading(never)[0], sensor.lastReading({ sensorState: 'OK', sensorLastSeen: null })[0]], ['–°C', '–', '–']);
  assert.deepEqual([boiler.boilerMax({ boilerMax: 80 })[0], sensor.lastReading({ sensorState: 'OK', sensorLastSeen: 0 })[0]], ['80°C', '0 s ago']);
  FIXES.showUnknownAsDash = false;
  assert.deepEqual([boiler.boilerMax({ boilerMax: 0 })[0], sensor.lastReading(never)[0]], ['0°C', '0 s ago']);
});
