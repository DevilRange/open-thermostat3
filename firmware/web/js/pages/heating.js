// Heating (spec 03e, 6.4): algorithm with its settings, limits of the boiler, outside temperature.
import { banner, button, flash, linkRow, row, rowValue } from '../blocks.js';
import { CurveEditor } from '../curve-editor.js';
import { el, marked, setText } from '../dom.js';
import { burnerSections, followBurner } from '../burner-section.js';
import { areExtrasClosed } from '../extras.js';
import { FIXES } from '../fixes.js';
import { SAVE_ADDRESS } from '../form-state.js';
import { NO_NUMBER, toNumber } from '../formats.js';
import { asksForFloor, demandTexts, designFlow, floorFault, floorInUse, outsideOf, sourceHint, sourceValue } from '../heating-view.js';
import { showError, showSuccess } from '../messages.js';
import { readRepeatedly, reasonOf, sendJson } from '../net.js';
import { VENDORS_SOURCE, outsideText } from '../outside-view.js';
import { START_PID, startFloor, startFloorFollower } from '../pid-start.js';
import { buildSettingsPage } from '../settings-page.js';
import { FIELDS } from '../texts-fields.js';
import { HEATING, OUTSIDE, SETTINGS } from '../texts.js';

const LIVE_PERIOD_MS = 8000;
const [PID, CURVE, CONSTANT, HYBRID] = [0, 1, 2, 3];
const HAS_START_VALUES = FIXES.startValuesOfPid && FIXES.ownPidFloor;
/** With the PID first, because it suits most homes. The original begins with Hybrid. */
const ALGORITHMS = HAS_START_VALUES ? HEATING.algorithms : [HYBRID, PID, CURVE, CONSTANT].map(wanted => HEATING.algorithms.find(([value]) => value === wanted));
const TUNINGS = { gentle: { pidKp: 10, pidKi: 0.003 }, classic: { pidKp: 30, pidKi: 0.01 } };
const [WEATHER_API, OPEN_WEATHER_MAP] = [4, 5];
const MODULATION = { address: '/save-max-mod-level', together: ['maxRelModLevel', 'loopMaxRelModLevel'] };
const TEMPERATURE = { kind: 'number', unit: '°C' };
/** The original's fields cut off what is stored, for example a Ki of 0.008. */
const WIDER = FIXES.roomForNumbers ? { width: 'wide' } : {};
const BOOST_FIELDS = [
  { name: 'boostDelta', isExtra: true, ...TEMPERATURE, min: 0.5, max: 5, step: 0.5 },
  { name: 'boostMinutes', isExtra: true, kind: 'number', min: 15, max: 720, step: 15, whole: true, unit: 'min' },
];

const KEY = FIXES.tellOpenKeys ? { hint: HEATING.openKey } : {};
/** In the list only while it is stored. */
const RETIRED = FIXES.tellOutsideInUse ? { retired: [[VENDORS_SOURCE, HEATING.vendorsSource]] } : {};

/** Conditions on what is chosen on the page, saved or not. */
const algorithmIs = (...wanted) => form => wanted.includes(form.value('heatingAlgorithm'));
const sourceIs = (...wanted) => form => wanted.includes(form.value('outsideSource'));
const PLACE = { kind: 'number', step: 0.0001, width: FIXES.roomForNumbers ? 'widest' : 'wide', when: sourceIs(WEATHER_API, OPEN_WEATHER_MAP) };

let editor;
let live = null; // the last answer of /config-thermostat-state
let floorIsLowered = false; // the page has lowered a floor that the person never set
let answersToWait = 0; // the first answer after saving can still tell what was in use before
const demandValue = rowValue(NO_NUMBER);
const demandRow = row({ label: HEATING.demand, hint: HEATING.demandUnknown }, demandValue);
const sourceState = rowValue(HEATING.noData);
const sourceRow = row({ label: HEATING.source, hint: ' ' }, sourceState);
const warning = banner('warning', OUTSIDE.none);
warning.hidden = true;

function tuningRow({ form, rowOf }) {
  const fill = values => () => {
    const changed = Object.keys(values).filter(name => toNumber(form.value(name)) !== values[name]);
    form.set(values);
    changed.forEach(name => flash(rowOf(name)));
  };
  const standard = () => fill({ ...START_PID, pidFloor: startFloor(form.number('chMax')) })();
  return row({ label: HEATING.tuning, hint: HAS_START_VALUES ? HEATING.tuningHintWithFloor : HEATING.tuningHint, look: HAS_START_VALUES ? 'wrapped' : '' },
    HAS_START_VALUES && button(HEATING.standard, { small: true, onclick: standard }),
    button(HEATING.gentle, { small: true, onclick: fill(TUNINGS.gentle) }), button(HEATING.classic, { small: true, onclick: fill(TUNINGS.classic) }));
}

/** For somebody who comes from the heating curve: which design flow of Hybrid belongs to it. */
function designRow({ form }) {
  const note = el('div');
  const element = el('div', { class: 'row design-note', hidden: true }, note);
  form.onChange(() => {
    const justSaved = form.changedNames.length === 0 && algorithmIs(HYBRID)(form);
    if (justSaved) return; // the text stays until the next change
    const slope = form.number('curveSlope');
    element.hidden = !(algorithmIs(HYBRID)(form) && form.loadedValue('heatingAlgorithm') === CURVE && slope < 0);
    note.replaceChildren(...marked(HEATING.design(designFlow(form.number('curveOffset'), slope))).flat());
  });
  return element;
}

/** The firmware ignores a 0 for the integral. */
const zeroIntegral = (value, form) => (FIXES.checkNumbersBeforeSending && form.isChanged('pidIntegral') && toNumber(value) === 0 ? HEATING.noZero : null);

/** CH max and the algorithm decide too, so a change of them can be refused because of a floor that is stored already. Without the PID the floor does nothing. */
function checkFloor(value, form) {
  const matters = form.isChanged('pidFloor') || (algorithmIs(PID)(form) && (form.isChanged('chMax') || form.isChanged('heatingAlgorithm')));
  return matters ? floorFault(toNumber(value), form.number('chMax')) : null;
}
const FLOOR_FIELD = { name: 'pidFloor', isExtra: true, ...TEMPERATURE, min: 0, max: 60, step: 0.5, unset: 0, check: checkFloor, when: algorithmIs(PID) };

let floorWasNeverStored = false;
/** For a thermostat that had the PID floor patch, where CH min was the floor (docs/features/F11-moving-in-and-back.md, A5). Either answer stores the floor, so the question never comes back. */
const FLOOR_QUESTION = {
  when: form => floorWasNeverStored && algorithmIs(PID)(form) && asksForFloor(toNumber(form.loadedValue('pidFloor')), toNumber(form.loadedValue('chMin'))),
  build({ form, values, extras, unsaved }) {
    floorWasNeverStored = values.pidFloor === null && !areExtrasClosed(values);
    const text = el('span', {});
    async function store(settings) {
      try {
        await sendJson(SAVE_ADDRESS, settings);
      } catch (error) {
        showError(SETTINGS.saveFailed(await reasonOf(error)));
        return;
      }
      floorWasNeverStored = false;
      form.set(settings);
      form.accept(new Map(Object.keys(settings).map(name => [name, form.value(name)])));
      showSuccess(SETTINGS.saved);
      extras.checkLater();
      unsaved.checkLater();
    }
    const use = button(HEATING.useAsFloor, { small: true, onclick: () => store({ pidFloor: toNumber(form.loadedValue('chMin')), chMin: 0 }) });
    const update = () => {
      const chMin = toNumber(form.loadedValue('chMin'));
      const fault = floorFault(chMin, toNumber(form.loadedValue('chMax')));
      use.hidden = Boolean(fault);
      setText(text, fault ? HEATING.floorDoesNotFit(chMin, fault) : HEATING.floorQuestion(chMin));
    };
    update();
    form.onChange(update);
    return el('div', { class: 'row wrapped question' }, text, use, button(HEATING.keepFloor, { small: true, onclick: () => store({ pidFloor: 0 }) }));
  },
};

function curveRow({ form }) {
  editor = new CurveEditor(({ offset, slope }) => form.set({ curveOffset: offset, curveSlope: slope }));
  return el('div', { class: 'row drawing' }, editor.element);
}

buildSettingsPage({
  page: 'heating',
  loads: ['/config-state', '/system-data'],
  sections: [
    {
      title: HEATING.algorithm,
      rows: [
        { name: 'heatingAlgorithm', kind: 'choice', radio: true, options: ALGORITHMS },
        () => demandRow,
        { build: () => linkRow({ label: HEATING.hybrid, hint: HEATING.hybridHint, href: '/algo' }), when: algorithmIs(HYBRID) },
        designRow,
        { name: 'pidKp', kind: 'number', min: 0, max: 99, step: 0.1, ...WIDER, when: algorithmIs(PID) },
        { name: 'pidKi', kind: 'number', min: 0, max: 1, step: 0.001, ...WIDER, when: algorithmIs(PID) },
        ...(FIXES.ownPidFloor ? [FLOOR_FIELD, FLOOR_QUESTION] : []),
        { build: tuningRow, when: algorithmIs(PID) },
        { name: 'curveOffset', ...TEMPERATURE, min: 20, max: 80, step: 0.5, when: algorithmIs(CURVE) },
        { name: 'curveSlope', kind: 'number', step: 0.1, when: algorithmIs(CURVE) },
        { build: curveRow, when: algorithmIs(CURVE) },
        { name: 'curveOffset', texts: 'constFlow', ...TEMPERATURE, min: 20, max: 80, when: algorithmIs(CONSTANT) },
        { name: 'hysteresisTop', ...TEMPERATURE, min: -10, max: 10, step: 0.1, ...WIDER, together: ['hysteresisBot'], when: algorithmIs(CURVE, CONSTANT) },
        { name: 'hysteresisBot', ...TEMPERATURE, min: -10, max: 10, step: 0.1, ...WIDER, together: ['hysteresisTop'], when: algorithmIs(CURVE, CONSTANT) },
      ],
      more: [{ name: 'pidIntegral', kind: 'number', step: 0.1, ...WIDER, check: zeroIntegral, when: algorithmIs(PID) }],
    },
    {
      title: HEATING.limits,
      rows: [
        { name: 'chMax', ...TEMPERATURE, min: 0, max: 80, together: ['chMin'] },
        { name: 'chMin', ...TEMPERATURE, min: 0, max: 80, together: ['chMax'] },
        { name: 'maxRelModLevel', storedAs: 'modLevel', kind: 'number', min: 0, max: 100, whole: true, unit: '%', ...MODULATION },
      ],
      more: [
        { name: 'loopMaxRelModLevel', storedAs: 'loopMaxModLvl', kind: 'switch', ...MODULATION },
        { name: 'roomSpStep', ...TEMPERATURE, min: 0.1, max: 1, step: 0.1 },
        { name: 'roomSpMin', ...TEMPERATURE, min: 5, max: 30, whole: true },
        { name: 'roomSpMax', ...TEMPERATURE, min: 5, max: 30, whole: true },
        ...(FIXES.configurableBoost ? BOOST_FIELDS : []),
      ],
    },
    ...(FIXES.burnerProtection ? burnerSections(algorithmIs(HYBRID)) : []),
    {
      title: HEATING.weather,
      when: algorithmIs(CURVE, HYBRID),
      rows: [
        { name: 'outsideSource', kind: 'choice', options: HEATING.sources, ...RETIRED },
        () => sourceRow,
        { name: 'weatherApiKey', kind: 'text', ...KEY, when: sourceIs(WEATHER_API) },
        { name: 'openWeatherMapApiKey', kind: 'text', ...KEY, when: sourceIs(OPEN_WEATHER_MAP) },
        { name: 'useFeelsLikeTemp', kind: 'switch', when: sourceIs(WEATHER_API, OPEN_WEATHER_MAP) },
        { name: 'locationLat', ...PLACE },
        { name: 'locationLng', ...PLACE },
      ],
      more: [{ name: 'extSensorOffset', ...TEMPERATURE, min: -6.3, max: 6.3, step: 0.05, ...WIDER }],
    },
  ],
}).then(page => {
  if (!page) return;
  if (FIXES.burnerProtection) followBurner(page, algorithmIs(HYBRID));
  follow(page);
});

function follow({ form, main, rowOf }) {
  main.prepend(warning);
  const update = () => {
    drawWarning(form);
    editor.setCurve({ offset: form.number('curveOffset'), slope: form.number('curveSlope'), chMin: form.number('chMin'), chMax: form.number('chMax') });
  };
  update();
  drawSource(form);
  form.onChange(update);
  if (HAS_START_VALUES) {
    const lowerStartFloor = startFloorFollower(form, algorithmIs(PID));
    form.onChange(() => {
      floorIsLowered = lowerStartFloor();
      drawFloor(form, rowOf);
    });
  }
  for (const name of ['hysteresisTop', 'hysteresisBot']) rowOf(name).addEventListener('change', () => warnAboutBand(form)); // when the field is left
  const read = () => readRepeatedly('/config-thermostat-state', LIVE_PERIOD_MS, answer => {
    live = answer;
    answersToWait = Math.max(0, answersToWait - 1);
    drawWarning(form, { atAnswer: true });
    drawDemand();
    drawSource(form);
    drawFloor(form, rowOf);
    editor.setLive(answer);
  });
  let end = read();
  const inUse = () => ['outsideSource', 'heatingAlgorithm', 'pidFloor', 'chMax'].map(name => form.loadedValue(name)).join();
  let before = inUse();
  form.onChange(() => {
    if (inUse() === before) return;
    before = inUse();
    answersToWait = 2;
    drawFloor(form, rowOf);
  });
  let source = form.loadedValue('outsideSource');
  form.onChange(() => {
    if (!FIXES.warnAsTheControlSees || form.loadedValue('outsideSource') === source) return;
    source = form.loadedValue('outsideSource'); // saved: what the thermostat measures now comes from elsewhere, so ask at once
    end();
    end = read();
  });
}

function warnAboutBand(form) {
  if (form.number('hysteresisTop') < form.number('hysteresisBot')) showError(HEATING.bandWrong);
}

function drawDemand() {
  const [value, hint] = demandTexts(live);
  setText(demandValue, value);
  setText(demandRow.querySelector('.row-hint'), hint);
}

/** The curve that is in use has no outside temperature. The original judges what is chosen on the page, and only at an answer (B137). */
function drawWarning(form, { atAnswer = false } = {}) {
  if (!live) return;
  if (FIXES.tellOutsideInUse && live.curveOutsideState) tellOutside(form);
  else if (FIXES.warnAsTheControlSees) warning.hidden = !(form.loadedValue('heatingAlgorithm') === CURVE && live.outsideTemp === null);
  else if (atAnswer) warning.hidden = !(algorithmIs(CURVE)(form) && outsideOf(form.value('outsideSource'), live) === null);
}

/** With most sources the heating goes on without a value (spec 03c, 3c-9). */
function tellOutside(form) {
  const source = form.loadedValue('outsideSource');
  const text = form.loadedValue('heatingAlgorithm') === CURVE && outsideText(live, source);
  warning.hidden = !text;
  if (text) setText(warning.querySelector('.banner-text'), source === VENDORS_SOURCE ? `${text} ${OUTSIDE.chooseAnother}` : text);
}

/** For the choices on the page, but only at each answer of the thermostat: a new choice shows after up to 8 s, as in the original. */
function drawSource(form) {
  const source = form.value('outsideSource');
  setText(sourceRow.querySelector('.row-hint'), sourceHint(source));
  setText(sourceState, sourceValue(source, live, answersToWait ? undefined : form.loadedValue('outsideSource')));
}

/** The floor that is stored, not the one in the field; but first that the page has lowered the one in the field. Only the PID works with it. */
function drawFloor(form, rowOf) {
  if (!FIXES.tellFloorInUse || !FIXES.ownPidFloor) return;
  const isTold = answersToWait === 0 && form.loadedValue('heatingAlgorithm') === PID;
  const inUse = isTold ? floorInUse(toNumber(form.loadedValue('pidFloor')), live?.pidFloorInUse) : null;
  const text = floorIsLowered ? HEATING.floorLowered(form.number('pidFloor')) : inUse;
  setText(rowOf('pidFloor').querySelector('.row-hint'), [FIELDS.pidFloor.hint, text].filter(Boolean).join('. '));
}
