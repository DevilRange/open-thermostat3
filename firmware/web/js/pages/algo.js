// Hybrid algorithm (spec 03e, 6.8).
import { banner, button, card, cardNote, flash, openedSection, row, sectionTitle, statusCard, statusRow } from '../blocks.js';
import { curvePreview } from '../curve-preview.js';
import { ask } from '../dialog.js';
import { el, setText } from '../dom.js';
import { FIXES } from '../fixes.js';
import { FormState } from '../form-state.js';
import { firstChoices, isRunning, looksLikeHeatPump, profile, stateBanner, statusTexts } from '../hybrid-view.js';
import { showError, showInfo, showSuccess } from '../messages.js';
import { readRepeatedly, sendJson } from '../net.js';
import { buildSettingsPage, fieldRow } from '../settings-page.js';
import { HYBRID } from '../texts-hybrid.js';
import { HOME } from '../texts.js';

const STATE = '/algo-state';
const PERIOD_MS = 5000;
const CLOSED_KEY = 'ot3_heat_pump_hint_closed';
const HEAT_PUMP = 2;
const NOW_ROWS = ['control', 'target', 'room', 'correction', 'outside', 'status'];
const DIAGNOSTIC_ROWS = ['curveFlow', 'attenuated', 'duty', 'starts', 'boiler', 'capabilities', 'state'];
const DAY_ROWS = ['dayStarts', 'burning', 'average', 'error', 'condensing'];

const number = (name, min, max, unit, step = 1) => ({ name, kind: 'number', min, max, step, unit });
const count = (...settings) => ({ ...number(...settings), whole: true }); // the thermostat ignores fractions
const onOff = name => ({ name, kind: 'switch' });
const isOn = name => form => form.value(name);
const numbered = texts => [...texts.entries()];

const preview = curvePreview();
const calibration = { label: el('span'), hint: el('span', { class: 'row-hint' }), place: el('div') };
let state;

const page = await buildSettingsPage({
  page: 'hybrid',
  loads: FIXES.tellClosedExtras ? ['/config-state', STATE] : [STATE], // the first one tells whether our own settings can be saved
  sections: [
    {
      title: HYBRID.comfort,
      rows: [
        () => preview.element,
        number('flowAtDesign', 28, 85, '°C'), number('trimAuth', 0, 15, 'K'),
        onOff('adaptCurve'), onOff('quickSetback'), ...(FIXES.switchOpenWindowDetection ? [{ ...onOff('openWindowEn'), unset: true, isExtra: true }] : []), onOff('optStart'),
        { ...count('maxPreheatMin', 30, 360, 'min'), when: isOn('optStart') },
      ],
      more: [
        number('emitExp', 1, 1.4, '', 0.05), number('outFilterH', 0.5, 6, 'h', 0.5), number('bldTimeConstH', 5, 60, 'h'),
        number('heatLimitD', 0, 8, 'K'), number('kpBase', 1, 5, '', 0.5),
      ],
    },
    {
      title: HYBRID.cycling,
      rows: [count('minBurnSec', 60, 900, 's'), count('minOffSec', 60, 900, 's'), count('maxCyclesH', 2, 12), onOff('pwmLowLoad')],
      more: [number('dmRelease', 0, 120, 'K·min'), number('rampLimit', 0.3, 3, 'K/min', 0.1)],
    },
    {
      title: HYBRID.safety,
      rows: [
        { name: 'applType', kind: 'choice', options: numbered(HYBRID.appliances) }, onOff('frostProt'),
        { ...number('frostTemp', 2, 10, '°C'), when: isOn('frostProt') },
      ],
      more: [number('condTarget', 0, 58, '°C'), number('boilerFloor', 0, 60, '°C'), number('emitterCap', 0, 60, '°C')],
    },
    {
      title: HYBRID.water,
      rows: [
        onOff('legionellaEn'),
        { name: 'legionellaDay', kind: 'choice', short: true, options: numbered(HOME.weekdays), when: isOn('legionellaEn') },
        {
          build: () => row({ label: HYBRID.boost, hint: HYBRID.boostHint }, button(HYBRID.boostButton, { small: true, onclick: runBoost })),
          when: isOn('legionellaEn'),
        },
      ],
    },
    {
      title: HYBRID.service,
      rows: [
        () => el('div', { class: 'row' }, el('div', { class: 'row-label' }, calibration.label, calibration.hint), calibration.place),
        () => row({ label: HYBRID.reset, hint: HYBRID.resetHint, look: 'danger' }, button(HYBRID.resetButton, { kind: 'danger', small: true, onclick: reset })),
      ],
    },
  ],
});
if (page) fillPage(page);

function fillPage({ form, values, main, rowOf, extras, unsaved }) {
  const rows = {};
  const statusRows = names => names.map(name => {
    rows[name] = statusRow(HYBRID[name]);
    return rows[name].element;
  });
  const banners = el('div', { class: 'banners' });
  const setup = quickSetup({ form, values, rowOf });
  main.prepend(
    banners, extras.element, unsaved.element,
    sectionTitle(HYBRID.now), statusCard(el('div', { class: 'status-list' }, statusRows(NOW_ROWS)), openedSection(HYBRID.diagnostics, ...statusRows(DIAGNOSTIC_ROWS))),
    sectionTitle(HYBRID.day), statusCard(...statusRows(DAY_ROWS)), cardNote(HYBRID.healthy),
    ...setup.elements);

  const showCurve = () => preview.show({
    room: state.roomSetpoint, flowAtDesign: form.value('flowAtDesign'), exponent: form.value('emitExp'),
    now: isRunning(state) && !state.ffAbsent && state.toutEff !== null && state.tsetFF !== null ? [state.toutEff, state.tsetFF] : null,
  });
  function use(answer) {
    state = answer;
    for (const [name, [text, tone]] of Object.entries(statusTexts(state))) rows[name].set(text, tone);
    showBanners(banners, looksLikeHeatPump(state, form.value('applType')), setup.review);
    showCalibration();
    showCurve();
  }
  use(values);
  main.addEventListener('input', showCurve); // as in the original only typing moves the curve at once, "Apply" with the next answer
  readRepeatedly(STATE, PERIOD_MS, use);
}

/** Drawn again only when something is different, so that the focus stays on a button. */
function showBanners(place, heatPump, review) {
  const about = stateBanner(state);
  const hint = heatPump && !sessionStorage.getItem(CLOSED_KEY);
  const wanted = JSON.stringify([about, hint]);
  if (place.dataset.shown === wanted) return;
  place.dataset.shown = wanted;
  const heating = () => el('a', { class: 'button second small', href: '/heating', text: HYBRID.heatingSettings });
  place.replaceChildren(
    ...(about ? [banner(about.tone, about.text, { button: about.link && heating() })] : []),
    ...(hint ? [banner('info', HYBRID.heatPump, {
      button: button(HYBRID.review, { small: true, onclick: review }),
      onClose: () => sessionStorage.setItem(CLOSED_KEY, '1'),
    })] : []));
}

/** Three lists that are no settings; "Apply" takes the values for the settings below from them. */
function quickSetup({ form, values, rowOf }) {
  const lists = { wzAppl: HYBRID.sources, wzEmit: HYBRID.emitters, wzBld: HYBRID.weights };
  const fields = Object.entries(lists).map(([name, texts]) => ({ name, kind: 'choice', options: numbered(texts) }));
  const chosen = new FormState(fields, firstChoices(values));
  const applyRow = row({ label: HYBRID.apply, hint: HYBRID.applyHint }, button(HYBRID.applyButton, { kind: 'main', small: true, onclick: apply }));

  function apply() {
    const wanted = profile(...fields.map(({ name }) => chosen.value(name)));
    const changed = Object.keys(wanted).filter(name => String(wanted[name]) !== String(form.value(name)));
    form.set(wanted);
    for (const name of changed) {
      const opened = rowOf(name).closest('details');
      if (opened) opened.open = true;
      flash(rowOf(name));
    }
    if (changed.length) showSuccess(HYBRID.applied(changed.length));
    else showInfo(HYBRID.matches);
  }
  function review() {
    chosen.set({ wzAppl: HEAT_PUMP });
    applyRow.scrollIntoView({ block: 'center' });
    flash(applyRow);
  }
  return {
    elements: [sectionTitle(HYBRID.setup), card(...fields.map(field => fieldRow(field, chosen)), applyRow), cardNote(HYBRID.setupNote)],
    review,
  };
}

function showCalibration() {
  const { calibrating, id14Honored } = state;
  setText(calibration.label, HYBRID.calibration);
  if (calibrating) setText(calibration.hint, HYBRID.calibrationRuns);
  else setText(calibration.hint, id14Honored ? HYBRID.calibrationHint : HYBRID.calibrationImpossible);
  const wanted = `${calibrating} ${id14Honored}`;
  if (calibration.shown === wanted) return;
  calibration.shown = wanted;
  calibration.place.replaceChildren(calibrating
    ? button(HYBRID.cancel, { kind: 'danger', small: true, onclick: () => act('cancel', HYBRID.calibrationCancelled) })
    : button(HYBRID.start, { small: true, onclick: calibrate, disabled: !id14Honored }));
}

async function act(action, done, question) {
  if (question && !await ask(question)) return;
  try {
    await sendJson('/algo-action', { action });
    showSuccess(done);
  } catch {
    showError(HYBRID.failed);
  }
}

function calibrate() {
  act('calibrate', HYBRID.calibrationStarted, { title: HYBRID.calibrationTitle, text: HYBRID.calibrationText, action: HYBRID.calibrationAction });
}

function runBoost() {
  act('legionella', HYBRID.boostStarted, { title: HYBRID.boostTitle, text: HYBRID.boostText, action: HYBRID.boostAction });
}

function reset() {
  act('reset', HYBRID.resetDone, { title: HYBRID.resetTitle, text: HYBRID.resetText, action: HYBRID.resetAction });
}
