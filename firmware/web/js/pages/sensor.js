// Room sensor (spec 03e, 6.5): where the room temperature comes from, and what happens without it.
import { row, rowLabel, rowValue } from '../blocks.js';
import { el, marked, setText } from '../dom.js';
import { FIXES } from '../fixes.js';
import { readRepeatedly } from '../net.js';
import { fallbackText, reducedText, repeatsText, statusNotice } from '../sensor-fallback.js';
import { buildSettingsPage, fieldRow } from '../settings-page.js';
import { SENSOR } from '../texts.js';
import { buildScan } from '../thermometer-scan.js';

const SOURCE = { address: '/save-sensor-config', together: ['mode', 'selectedDevice'] };
const TEMPERATURE = { kind: 'number', unit: '°C' };
/** What the firmware takes; the original offers more and says "Saved" to a value that is ignored (B92). */
const FEWEST_FALLBACK_C = FIXES.checkNumbersBeforeSending ? 1 : 0;
const MOST_BAD_READINGS = FIXES.checkNumbersBeforeSending ? 10 : 100;

const STATUS_PERIOD_MS = 5000;

const sourceIs = name => form => form.value('mode') === name;
const isWired = sourceIs('External');
const WIRED_OUTSIDE = 0; // value of outsideSource, which is set on the Heating page
/** The two settings about faults act on the wired sensor only, also while it just measures outside. */
const isWiredInUse = (form, values) => !FIXES.sensorPageFollowsSource || isWired(form) || values.outsideSource === WIRED_OUTSIDE;
const FALLBACK_FIELD = { name: 'sensorFallback', isExtra: true, kind: 'switch', when: form => form.value('mode') !== 'BuiltIn' };

const OFFSET = { name: 'intSensorOffset', ...TEMPERATURE, min: -6.3, max: 6.3, step: 0.05, width: FIXES.roomForNumbers ? 'wide' : '' };

/** One setting: it belongs to the wired sensor while that is chosen, otherwise to the built-in one, which may stand in for the chosen one. */
function offsetRow({ form }) {
  const [builtIn, wired] = [OFFSET, { ...OFFSET, texts: 'wiredSensorOffset' }].map(field => fieldRow(field, form));
  function show() {
    const isOfWired = FIXES.sensorPageFollowsSource && isWired(form);
    builtIn.hidden = isOfWired;
    wired.hidden = !isOfWired;
  }
  show();
  form.onChange(show);
  return el('div', {}, builtIn, wired);
}

let lastPicked = null;
const scan = buildScan(async address => {
  lastPicked = address;
  (await page).form.set({ selectedDevice: address });
});

function pairedRow({ form }) {
  const paired = rowValue('');
  function show() {
    if (!FIXES.discardResetsThermometer && lastPicked !== null && form.value('selectedDevice') !== lastPicked) {
      if (form.isChanged('mode')) form.set({ selectedDevice: lastPicked }); // the original also saves the discarded one (B96)
    }
    const address = FIXES.discardResetsThermometer ? form.value('selectedDevice') : lastPicked ?? form.value('selectedDevice');
    setText(paired, address || SENSOR.none);
    scan.unpick(address);
  }
  show();
  form.onChange(show);
  return row({ label: SENSOR.paired }, paired);
}

function pushRow({ values }) {
  return el('div', { class: 'row stacked' }, rowLabel(SENSOR.push),
    el('div', { class: `push-text ${FIXES.breakLongTopics ? 'breaks' : ''}`.trim() }, SENSOR.pushLines(values.mqttSensorTopic).map(parts => el('div', {}, marked(parts)))));
}

const page = buildSettingsPage({
  page: 'sensor',
  loads: ['/sensor-config-state', '/config-state'],
  sections: [
    {
      title: SENSOR.source,
      rows: [
        { name: 'mode', storedAs: 'tempSource', texts: 'sensorMode', readAs: 'sensorMode', kind: 'choice', radio: true, options: SENSOR.sources, ...SOURCE },
        { name: 'selectedDevice', storedAs: 'bleSensorAddr', readAs: 'bleAddr', kind: 'text', ...SOURCE, build: pairedRow, when: sourceIs('Bluetooth') },
        { build: () => scan.startRow, when: sourceIs('Bluetooth') },
        { build: () => scan.list, when: sourceIs('Bluetooth') },
        { build: pushRow, when: sourceIs('MQTT') },
        ...(FIXES.sensorFallback ? [FALLBACK_FIELD] : []),
      ],
    },
    { title: SENSOR.calibration, rows: [{ ...OFFSET, build: offsetRow }] },
    {
      title: SENSOR.failure,
      rows: [
        { name: 'heatOnSensorFailure', readAs: 'heatOnSensorFail', kind: 'switch' },
        { name: 'sensorFailureSp', ...TEMPERATURE, min: FEWEST_FALLBACK_C, max: 80, when: form => form.value('heatOnSensorFailure') },
      ],
      moreWhen: isWiredInUse,
      more: [
        { name: 'sensorFaultChangeThreshold', ...TEMPERATURE, min: 0, max: 10, step: 0.1 },
        { name: 'sensorFaultCountIgnore', kind: 'number', min: 0, max: MOST_BAD_READINGS, whole: true },
      ],
    },
  ],
});

page.then(built => {
  const texts = [FIXES.tellReducedStart && reducedText, FIXES.sensorFallback && fallbackText, FIXES.tellRepeatingThermometer && repeatsText].filter(Boolean);
  if (!built || !texts.length) return;
  const notices = texts.map(statusNotice);
  built.main.prepend(...notices.map(notice => notice.element));
  readRepeatedly('/system-status', STATUS_PERIOD_MS, status => notices.forEach(notice => notice.show(status)));
});
