// What the status rows of the page System say (spec 03e, 6.7). Each is [value, tone]. No access to the page: tested in tests/web.
import { FIXES } from './fixes.js';
import { NO_NUMBER, duration, n1, whole } from './formats.js';
import { SYSTEM } from './texts.js';

const GOOD_SIGNAL_DBM = -70;
const LEAST_MEMORY_KB = 20;

const text = value => [value === null || value === undefined || value === '' ? NO_NUMBER : String(value)];

/** 0 stands for "the boiler has not said" (B94). */
function boilerMax({ boilerMax: highest }) {
  return [SYSTEM.temperature(FIXES.showUnknownAsDash && highest === 0 ? NO_NUMBER : n1(highest))];
}

/** Without any reading so far the thermostat sends 0 or nothing (B94). */
function lastReading({ sensorLastSeen, sensorState }) {
  if (FIXES.showUnknownAsDash && (sensorLastSeen === null || sensorState === SYSTEM.sensorWaiting)) return [NO_NUMBER];
  return [SYSTEM.ago(duration(sensorLastSeen))];
}

function sensorTone(state) {
  if (state === 'OK') return 'ok';
  return state === SYSTEM.sensorWaiting ? 'idle' : 'fault';
}

export const STATUS_ROWS = {
  device: {
    firmware: status => text(status.fwVersion),
    uptime: status => [duration(status.uptime)],
    restart: status => text(status.restartReason), // ours, only sent after a crash, a watchdog or low voltage
    time: status => text(status.time),
    wifi: status => [SYSTEM.signal(whole(status.wifiRssi)), status.wifiRssi > GOOD_SIGNAL_DBM ? 'ok' : 'idle'],
    memory: status => [SYSTEM.memoryLeft(whole(status.memFreeTotal), whole(status.memFreeSmallest), status.memFrag), status.memFreeSmallest < LEAST_MEMORY_KB ? 'fault' : ''],
    storage: ({ nvsStatus }) => [...text(nvsStatus), FIXES.tellClosedStorage && nvsStatus === 'FAILED' ? 'fault' : ''],
  },
  sensor: {
    state: status => [status.sensorState, sensorTone(status.sensorState)],
    source: status => [SYSTEM.sensorNames[status.sensorType] ?? status.sensorType],
    lastReading,
    bleSignal: status => [SYSTEM.signal(whole(status.bleSensorRssi))],
    bleBattery: status => text(status.bleSensorBatt && SYSTEM.battery(status.bleSensorBatt)),
    bleLoss: status => text(status.bleSensorLoss),
    builtIn: status => [SYSTEM.temperature(n1(status.SensorInt))], // ours (F04), see showsBuiltIn
  },
  boiler: {
    link: status => [status.otStatus, status.otStatus === 'OK' ? 'ok' : 'fault'],
    memberId: status => text(status.memberIdBoiler),
    boilerMax,
    pressure: status => [SYSTEM.pressure(n1(status.chWaterPressure))],
    outside: status => [SYSTEM.temperature(n1(status.outsideTemperature))],
    exhaust: status => [SYSTEM.exhaustOther(status.exhaustTemperature)], // ours, see needsExhaustSwitch
    faultCode: status => [...text(status.faultCode), status.otStatus === 'Fault' && status.faultCode !== 0 ? 'fault' : ''],
    frameErrors: status => text(status.otErrStats),
    chip: status => [SYSTEM.chip(status)], // ours (F15), see showsChip
    chipRestarts: ({ chipSilent, chipRestarts, chipRestartedAgo }) => [SYSTEM.chipRestarts(chipSilent, chipRestarts, duration(chipRestartedAgo)), chipSilent ? 'fault' : ''], // ours (F13), see showsChipRestarts
  },
};

export const isBluetooth = status => status.sensorType === 'Bluetooth';
/** Only from ours: what the STM32 says about itself, null without an answer. */
export const showsChip = status => FIXES.showChip && status.chipProgram !== undefined;
/** Only from ours: the STM32 has stopped answering, or was restarted for that since the thermostat's own start. */
export const showsChipRestarts = status => FIXES.showChipRestarts && Boolean(status.chipSilent || status.chipRestarts);
/** Only sent while another sensor is the source and the built-in one has a value. */
export const showsBuiltIn = status => FIXES.showBuiltInSensor && Number.isFinite(status.SensorInt);
/** The boiler sends its exhaust temperature in another format and the switch that converts it is off (F02). These pages show the value only then. */
export const needsExhaustSwitch = status => FIXES.tellOtherExhaustFormat && Boolean(status.exhaustNeedsSwitch);
