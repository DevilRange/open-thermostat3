// Home (spec 03e, 6.1): dial, quick actions, tiles, link to the hot water, state of boiler and OpenTherm.
import { banner, foot, linkRow, sectionTitle, statusCard, statusRow } from '../blocks.js';
import { Dial } from '../dial.js';
import { el, icon, setText } from '../dom.js';
import { backInUseNotice, closedExtrasNotice, notSavedNotice } from '../extras.js';
import { FIXES } from '../fixes.js';
import { NO_NUMBER, n1, whole } from '../formats.js';
import { buildFrame } from '../frame.js';
import { BOOST, countedEnd, holdButtonLine, holdOf, holdStatus, isTileOld, limitsOf, nextLine, openThermStatus, roomSensorStatus, setpointStatus, waterLine } from '../home-view.js';
import { HouseClock } from '../house-clock.js';
import { showError } from '../messages.js';
import { openSocket, readJson, readRepeatedly, sendJson } from '../net.js';
import { outsideText } from '../outside-view.js';
import { fallbackText, isFallingBack, reducedText, repeatsText, statusNotice } from '../sensor-fallback.js';
import { FRAME, HOME } from '../texts.js';

const STATUS_PERIOD_MS = 5000;
const CURVE = 1; // heating algorithm
const TEXTS_PERIOD_MS = 30000;
/** Until the thermostat says something else. */
const FIRST = {
  room: { limits: { min: 5, max: 30, step: 0.5 }, target: 5 },
  manual: { limits: { min: 10, max: 80, step: 0.5 }, target: 60 },
};
const MODES = ['heat', 'manual', 'off'];
const MODES_WITH_COOLING = ['heat', 'cool', 'manual', 'off'];
const HOLDS = {
  boost: { iconName: 'zap', request: FIXES.configurableBoost ? { mode: 'boost' } : { mode: 'boost', minutes: 60 } }, // the thermostat knows its settings
  away: { iconName: 'footprints', request: { mode: 'away', temp: 16 } },
  vacation: { iconName: 'plane', request: { mode: 'vacation', temp: 10 } },
};
const TILES = ['flow', 'flame', 'pressure', 'outside'];

const clock = new HouseClock();
/** Everything received so far. */
const known = { boost: BOOST, message: null, status: null, algorithm: undefined, sensorMode: '', schedule: null, online: false, holdsRequested: new Set() };

const { main, setConnection } = buildFrame('home', { withConnection: true });
const send = openSocket({ onMessage: useMessage, onState: useConnection });
const dial = new Dial({ first: FIRST, onTarget: value => send(`c_target=${value}`), onMode: mode => send(`c_mode=${mode}`) });
dial.update({ modes: MODES });

const storagePlace = el('div');
const faultPlace = el('div');
const reduced = statusNotice(reducedText);
const fallback = statusNotice(fallbackText);
const repeats = statusNotice(repeatsText);
const outside = banner('warning', '');
outside.hidden = true;
const closedExtras = closedExtrasNotice();
const unsaved = notSavedNotice();
const backInUse = backInUseNotice(readSettings);
const quick = buildQuickActions();
const tiles = Object.fromEntries(TILES.map(name => [name, buildTile(name)]));
const waterRow = linkRow({ label: HOME.water, hint: NO_NUMBER, href: '/dhw', iconName: 'droplets', tone: 'water' });
const rows = {
  hold: statusRow(HOME.hold), openTherm: statusRow(HOME.openTherm, NO_NUMBER), roomSensor: statusRow(HOME.roomSensor, NO_NUMBER),
  setpoint: statusRow(HOME.setpoint, NO_NUMBER),
};
rows.hold.element.hidden = true;

main.append(
  el('div', { class: 'notices' }, storagePlace, faultPlace, reduced.element, fallback.element, repeats.element, outside, unsaved.element, closedExtras.element, backInUse.element), dial.element, quick.element,
  el('div', { class: 'tiles', role: 'group', 'aria-label': HOME.tileGroup }, TILES.map(name => tiles[name].element)),
  el('div', { class: 'card link-card' }, waterRow),
  sectionTitle(HOME.boiler), statusCard(Object.values(rows).map(row => row.element)), foot(FRAME.foot));

readRepeatedly('/system-status', STATUS_PERIOD_MS, useStatus);
readSettings();
if (FIXES.configurableBoost || FIXES.tellClosedExtras) document.addEventListener('visibilitychange', () => { if (!document.hidden) readSettings(); }); // may have been changed elsewhere
readOnce('/sensor-config-state', sensor => { known.sensorMode = sensor.sensorMode; });
readOnce('/schedule-state', state => { known.schedule = state.enabled ? JSON.parse(state.schedule) : null; });
setInterval(drawHold, TEXTS_PERIOD_MS);

function browserTimeS() {
  return Date.now() / 1000;
}

function readSettings() {
  return readOnce('/config-state', config => {
    known.algorithm = config.heatingAlgorithm;
    known.boost = { warmerK: config.boostDelta ?? BOOST.warmerK, minutes: config.boostMinutes ?? BOOST.minutes };
    known.outsideSource = config.outsideSource;
    if (known.status) drawTiles();
    drawOutside();
    closedExtras.show(config);
    backInUse.show(config);
  });
}

/** Extras of the page: without them it works as well, so an error is not shown. */
async function readOnce(address, use) {
  try {
    use(await readJson(address));
  } catch {
    return;
  }
  drawDial();
  drawHold();
  drawStatus();
}

function buildQuickActions() {
  const buttons = {};
  for (const [mode, { iconName }] of Object.entries(HOLDS)) {
    const line = el('span', { class: 'quick-line' });
    const element = el('button', { class: 'quick-button', type: 'button', 'data-hold': mode, onclick: () => requestHold(mode) },
      icon(iconName, 18), el('span', { class: 'quick-name', text: HOME.holds[mode].name }), line);
    buttons[mode] = { element, line };
  }
  const element = el('div', { class: 'quick', role: 'group', 'aria-label': HOME.holdGroup, hidden: true }, Object.values(buttons).map(button => button.element));
  return { element, buttons };
}

function buildTile(name) {
  const value = el('span', { text: NO_NUMBER });
  const unit = el('span', { class: 'tile-unit', text: HOME.units[name], hidden: true }); // until the first answer
  const line = el('div', { class: 'tile-value' }, value, unit);
  return { value, unit, line, element: el('div', { class: 'tile' }, el('div', { class: 'tile-name', text: HOME.tiles[name] }), line) };
}

async function requestHold(mode) {
  known.holdsRequested.add(mode);
  drawHold();
  try {
    await sendJson('/hold', holdOf(known.message)?.mode === mode ? { mode: 'off' } : HOLDS[mode].request);
  } catch {
    showError(HOME.holdFailed);
  }
  known.holdsRequested.delete(mode);
  drawHold();
}

function useConnection(state) {
  known.online = state === 'online';
  setConnection(state);
  if (FIXES.lockDialWhileOffline) dial.update({ locked: !known.online });
  drawHold();
}

function useMessage(news) {
  const message = { ...known.message, ...news }; // what a message leaves out stays as it was
  if (news.holdMode) message.countedUntil = countedEnd(news, browserTimeS());
  known.message = message;
  known.holdsRequested.clear();
  drawFault(message.c_error);
  drawDial();
  drawHold();
  setText(waterRow.querySelector('.row-hint'), waterLine(message));
}

function useStatus(status) {
  known.status = status;
  clock.read(status.time);
  if (FIXES.tellClosedStorage) drawStorage(status.nvsStatus === 'FAILED');
  reduced.show(status);
  if (FIXES.sensorFallback) fallback.show(status);
  repeats.show(status);
  drawOutside();
  unsaved.show(status);
  if (FIXES.burnerProtection) drawBurner(status.burnerProtectionNow);
  drawDial();
  drawHold();
  drawTiles();
  drawStatus();
}

/** The settings could not be opened at the start (docs/design-decisions.md, 44). */
function drawStorage(isClosed) {
  if (isClosed === storagePlace.hasChildNodes()) return;
  storagePlace.replaceChildren(...(isClosed ? [banner('danger', HOME.storageClosed)] : []));
}

/** The row is loaded with the first report, so only where the protection is on. */
async function drawBurner(report) {
  if (!report && !known.burner) return;
  if (!known.burner) {
    const module = await import('../burner-row.js').catch(() => null); // the next answer tries again
    if (!module || known.burner) return;
    known.burner = module.burnerRow(clock);
    quick.element.after(known.burner.element);
  }
  known.burner.show(report);
}

/** The curve works without a value of its source. The state is told for every algorithm, but only the curve heats by it (decision 65). */
function drawOutside() {
  const text = FIXES.tellOutsideInUse && known.status && known.algorithm === CURVE && outsideText(known.status, known.outsideSource);
  outside.hidden = !text;
  if (text) setText(outside.querySelector('.banner-text'), text);
}

function drawFault(error) {
  if ((faultPlace.dataset.error ?? '') === error) return;
  faultPlace.dataset.error = error;
  const text = FIXES.showErrorsAsTheyAre ? error : HOME.fault(error);
  faultPlace.replaceChildren(...(error ? [banner('danger', text)] : []));
}

function drawDial() {
  const { message, status } = known;
  if (!message) return;
  dial.update({
    limits: limitsOf(message),
    modes: message.c_cool_avail ? MODES_WITH_COOLING : MODES,
    mode: message.c_mode, action: message.c_action, target: message.c_target, current: message.c_current, error: message.c_error,
    source: FIXES.sensorFallback && isFallingBack(status) ? '' : HOME.sources[known.sensorMode] ?? '', // '': the built-in sensor
    modulation: Math.round(status?.relModLevel ?? 0) / 100, // whole percent, as the original draws it
  });
}

function drawHold() {
  const { message, schedule } = known;
  const nowS = browserTimeS();
  if (!message) return;
  const hold = holdOf(message);
  quick.element.hidden = message.c_mode !== 'heat' || message.holdMode === undefined;
  for (const [mode, { element, line }] of Object.entries(quick.buttons)) {
    element.disabled = !known.online || known.holdsRequested.has(mode);
    element.setAttribute('aria-pressed', String(hold?.mode === mode));
    setText(line, holdButtonLine(mode, { message, boost: known.boost, nowS }));
  }
  rows.hold.element.hidden = !hold;
  if (hold) rows.hold.set(...holdStatus(hold, clock, nowS));
  dial.update({ next: nextLine({ mode: message.c_mode, hold, schedule, status: known.status }, clock, nowS) });
}

function drawTiles() {
  const { otStatus, chTemp, flameOn, relModLevel, chWaterPressure, outsideTemp } = known.status;
  for (const [name, { element, unit }] of Object.entries(tiles)) {
    element.classList.toggle('pale', isTileOld(name, otStatus, known.outsideSource));
    unit.hidden = false;
  }
  setText(tiles.flow.value, n1(chTemp));
  setText(tiles.flame.value, flameOn ? whole(relModLevel) : '0');
  tiles.flame.line.classList.toggle('burning', Boolean(flameOn));
  setText(tiles.pressure.value, n1(chWaterPressure));
  setText(tiles.outside.value, n1(outsideTemp));
}

function drawStatus() {
  if (!known.status) return;
  rows.openTherm.set(...openThermStatus(known.status));
  rows.roomSensor.set(...roomSensorStatus(known.status));
  rows.setpoint.set(setpointStatus(known.algorithm, known.status.chTarget));
}
