// Every text of the Hybrid page (spec 03e, 6.8), in the form of texts.js.
import { FIELDS } from './texts-fields.js';

export const HYBRID = {
  algorithms: ['PID', 'Heating curve', 'Constant temperature'],
  notSelected: algorithm => `These settings do nothing yet: “${algorithm}” controls the boiler. Choose Hybrid on the page Heating.`,
  heatingSettings: 'Heating settings', manual: 'In the mode Manual the boiler uses the temperature you set. Hybrid goes on when you choose Auto.',
  withoutOutside: 'The outside temperature is missing. Until it is back, Hybrid looks only at the room temperature.',
  heatPump: 'Your boiler can cool or allows at most 60 °C, like a heat pump. If it is one, use the profile for it.', review: 'Review',
  now: 'Right now',
  control: 'Hybrid control', active: 'Active', paused: 'Paused — manual override', off: algorithm => `Off — ${algorithm} selected`,
  target: 'Boiler water target', degrees: value => `${value} °C`,
  room: 'Room temperature', roomValue: (now, target) => `${now}° now · ${target}° target`,
  correction: 'Room correction', kelvin: value => `${value} K`, outside: 'Outside (used by curve)', notAvailable: 'not available',
  status: 'Status', normal: 'Normal',
  flags: {
    calibrating: 'Calibrating', coasting: 'Coasting down (setback)', heatLimited: 'Paused — warm enough outside', condGuard: 'Condensing guard',
    openWindow: 'Open window detected', reachAssist: 'Catch-up boost', pwmId14Hold: 'Low-load pulsing', dhwBoost: 'Hot-water boost',
  },
  diagnostics: 'Diagnostics', curveFlow: 'Curve flow (before trim)', attenuated: 'Outside (attenuated)',
  duty: 'Duty · degree-minutes', dutyValue: (duty, minutes) => `${duty} · ${minutes} K·min`, percent: value => `${value}%`,
  starts: 'Burner starts (lifetime)', startsValue: (starts, hours) => `${starts} · ${hours} h`,
  boiler: 'Boiler reports', boilerValue: (power, least) => `${power} kW · min ${least}%`, capabilities: 'Capability map', state: 'Controller state',
  day: 'Last 24 h', dayStarts: 'Burner starts', burning: 'Burning time', minutes: value => `${value} min`, average: 'Average burn',
  error: 'Room error (RMS)', errorValue: value => `±${value} K`, condensing: 'Condensing share',
  healthy: 'Good signs: few and long burns, a room error below 0.3 K, much condensing.',
  setup: 'Quick setup',
  setupNote: 'Choose what you have. Apply enters suitable values below and marks what changed. They count once you save.',
  sources: ['Condensing gas boiler', 'Non-condensing / oil boiler', 'Heat pump', 'Hybrid heat pump'],
  emitters: ['Radiators', 'Underfloor heating', 'Mixed (radiators + underfloor)', 'Fan coils'],
  weights: ['Light (timber / apartment)', 'Medium', 'Heavy (masonry, thick walls)'],
  apply: 'Apply profile', applyHint: 'Enters suitable values below', applyButton: 'Apply',
  applied: count => `${count} ${count === 1 ? 'setting' : 'settings'} changed and marked below. Save to use the profile.`,
  matches: 'Settings already match this profile',
  comfort: 'Comfort & heating curve', cycling: 'Cycling protection', safety: 'Appliance & safety', water: 'Hot water', service: 'Service',
  appliances: ['Condensing gas boiler', 'Non-condensing / oil boiler', 'Heat pump', 'Hybrid'],
  preview: 'Heating curve preview', previewNote: ['Water over outside temperature, °C · ', ' at −10 °C · ', ' now'], dot: '●',
  boost: 'Run the boost now', boostHint: 'Once, 60 °C for an hour', boostButton: 'Run…',
  boostTitle: 'Heat the hot water to 60 °C now?', boostText: 'The hot-water setpoint is 60 °C for one hour. Only useful with a storage tank.', boostAction: 'Run boost', boostStarted: 'Boost started',
  calibration: 'OPV calibration', calibrationHint: 'Finds the water temperature at the boiler’s lowest power. Takes up to 20 minutes',
  calibrationRuns: 'Running: the boiler works at its lowest power', calibrationImpossible: 'Not possible: this boiler does not follow the power limit (message 14)',
  start: 'Start…', cancel: 'Cancel', calibrationTitle: 'Start OPV calibration?', calibrationAction: 'Start',
  calibrationText: 'The boiler runs at its lowest power for up to 20 minutes, with a setpoint of 65 °C or your lower limit. A cold room gets less heat meanwhile; a warm room is heated too, even with heating off.',
  calibrationStarted: 'Calibration started', calibrationCancelled: 'Calibration cancelled',
  reset: 'Reset learned state', resetHint: 'Hybrid forgets what it knows about your house and boiler', resetButton: 'Reset…',
  resetTitle: 'Reset learned state?', resetAction: 'Reset', resetDone: 'Learned state reset', failed: 'Action failed',
  resetText: 'Hybrid forgets the curve correction, the calibration, the warm-up time and how far the gentle start is, and learns them again. Your own settings stay.',
};

Object.assign(FIELDS, {
  wzAppl: {
    label: 'Heat source',
    help: 'Sets burn times, ramp and condensing guard.\nCondensing gas boiler: normal times, guard on.\nNon-condensing or oil: guard off, at least 50 °C.\nHeat pump: runs of 10 minutes, ramp 0.5 K/min.\nHybrid heat pump: the same, guard on.',
  },
  wzEmit: {
    label: 'Heat emitters',
    help: 'Sets the shape of the curve and the limits of the water temperature.\nRadiators: exponent 1.3, 60 °C at −10 °C outside.\nUnderfloor: 1.1, 40 °C, never above 50 °C.\nMixed: 1.2, 50 °C.\nFan coils: 1.0, 55 °C.',
  },
  wzBld: {
    label: 'Building weight',
    help: 'How long the building keeps its heat.\nLight (timber, apartment): 15 h.\nMedium: 25 h.\nHeavy (masonry, thick walls): 40 h.',
  },
  flowAtDesign: {
    label: 'Flow at −10 °C outside', hint: 'Sets the whole weather curve',
    help: 'Higher: warmer radiators, faster warm-up, less efficient.\nUsual: radiators 35–85 °C, underfloor 28–50, heat pump 30–60. Default: 55 °C.',
  },
  trimAuth: {
    label: 'Room trim authority',
    help: 'How far the room temperature may move the water setpoint away from the curve, up or down. 0 = the curve alone.\nRange: 0–15 K. Usual: radiators 10, underfloor and heat pump 5. Default: 8 K.',
  },
  adaptCurve: {
    label: 'Self-learning curve', hint: 'Refines the curve each night',
    help: 'Once a night, at 03:00, moves “Flow at −10 °C outside” by at most 1 K if the room correction was needed often. Settles in two to four weeks.\nDefault: on.',
  },
  quickSetback: {
    label: 'Quick setback',
    help: 'When the target drops by 1 K or more, heating stops at once and the room cools down by itself.\nDefault: on.',
  },
  openWindowEn: {
    label: 'Open window detection',
    help: 'Heating pauses for up to 30 minutes when the room cools down suddenly. Switch it off if the value comes from changing rooms or a place near an air conditioner.\nDefault: on.',
  },
  optStart: {
    label: 'Be warm by schedule (optimum start)',
    help: 'Starts early enough that the room is warm at the time in the schedule. The thermostat learns how long that takes, but only on days when the room was warm in time. If it is late again and again, set the time in the schedule earlier. Changing the target meanwhile cancels it.\nDefault: on.',
  },
  maxPreheatMin: {
    label: 'Preheat cap',
    help: 'Earliest start before the time in the schedule.\nRange: 30–360 min. Default: 180 min.',
  },
  emitExp: {
    label: 'Emitter exponent',
    help: 'Shape of the curve. Radiators 1.3, mixed 1.2, underfloor 1.1, fan coils 1.0.\nRange: 1.0–1.4. Default: 1.25.',
  },
  outFilterH: {
    label: 'Outside-temp filter',
    help: 'Smooths the outside temperature for the curve over this time.\nRange: 0.5–6 h. Default: 2 h.',
  },
  bldTimeConstH: {
    label: 'Building time constant',
    help: 'How slowly the building follows the outside temperature; used for the heating limit.\nRange: 5–60 h. Default: 25 h.',
  },
  heatLimitD: {
    label: 'Heating limit delta', hint: '0 = off',
    help: 'No heating while the smoothed outside temperature is above the room target minus this value. A cold room or frost overrules it.\nRange: 0–8 K, 0 = off. Default: 3 K.',
  },
  kpBase: {
    label: 'Gain base',
    help: 'Strength of the room correction.\nRange: 1–5. Usual: radiators 3, underfloor and heat pump 2. Default: 2.5.',
  },
  minBurnSec: {
    label: 'Minimum burn time',
    help: 'Once lit, the burner stays on at least this long. The main protection against short burns.\nRange: 60–900 s. Default: 180 s (underfloor 300, heat pump 600).',
  },
  minOffSec: {
    label: 'Minimum off time',
    help: 'The burner stays off at least this long. The next start also waits for the degree-minutes.\nRange: 60–900 s. Default: 300 s (heat pump 600).',
  },
  maxCyclesH: {
    label: 'Max starts per hour',
    help: 'Most burner starts in an hour. Also sets the rhythm of low-load pulsing.\nRange: 2–12. Default: 6 (heat pump 3).',
  },
  pwmLowLoad: {
    label: 'Low-load pulsing',
    help: 'When the house needs less than the boiler\'s lowest power: a few long burns instead of many short ones. Starts by itself once the boiler is known; better after an OPV calibration.\nDefault: on.',
  },
  dmRelease: {
    label: 'Degree-minutes release',
    help: 'After a stop, the next start waits until this much heat is missing (degrees × minutes). Most important for heat pumps.\nRange: 0–120 K·min. Default: 30 (heat pump 60).',
  },
  rampLimit: {
    label: 'Flow ramp limit',
    help: 'How fast the water setpoint may rise. Helps condensing and protects heat pumps. Boilers may go faster if the room is more than 2 K too cold. In the first 48 h of heating: at most 1 K/min.\nRange: 0.3–3 K/min. Default: 1.5.',
  },
  applType: {
    label: 'Appliance type',
    help: 'Chooses the protection: condensing guard (gas), lowest burn temperature (non-condensing, oil), or long times and a slow ramp (heat pump, hybrid).',
  },
  frostProt: {
    label: 'Frost protection',
    help: 'Heats with at least 35 °C water when the room falls below the threshold, even in mode Off.\nDefault: on.',
  },
  frostTemp: {
    label: 'Frost threshold',
    help: 'Room temperature below which the frost protection heats.\nRange: 2–10 °C. Default: 6 °C.',
  },
  condTarget: {
    label: 'Condensing guard target', hint: '0 = off',
    help: 'While the returning water (message 28) is warmer than this and the room is near its target, the setpoint is lowered a little so that the boiler condenses.\nRange: 45–58 °C, 0 = off. Default: 52 °C (underfloor 50).',
  },
  boilerFloor: {
    label: 'Non-condensing burn floor', hint: '0 = off',
    help: 'For non-condensing and oil boilers: during long burns the setpoint does not go below this, against condensate in the boiler.\nRange: 45–60 °C, 0 = off. Default: 0; non-condensing 50.',
  },
  emitterCap: {
    label: 'Emitter safety cap', hint: 'UFH screed · 0 = off',
    help: 'Last limit of the water temperature, after everything else. Protects the screed of underfloor heating.\nRange: 35–60 °C, 0 = off. Default: 0; underfloor 50.',
  },
  legionellaEn: {
    label: 'Weekly hot-water sanitation', hint: 'Cylinder systems only',
    help: 'Heats the hot water to 60 °C for one hour once a week. Only for boilers with a tank that may reach 60 °C; not needed with instant hot water.\nDefault: off.',
  },
  legionellaDay: {
    label: 'Boost day',
    help: 'The weekly run starts on this day at 02:00.\nDefault: Sunday.',
  },
});
