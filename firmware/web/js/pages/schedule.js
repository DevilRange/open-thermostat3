// Weekly schedule (spec 03e, 6.3).
import { banner, button, card, iconBox, row, rowLabel } from '../blocks.js';
import { listField, stepper, switchControl } from '../controls.js';
import { openDialog } from '../dialog.js';
import { el, icon, pressable, setText } from '../dom.js';
import { notSavedNotice } from '../extras.js';
import { FIXES } from '../fixes.js';
import { FormState } from '../form-state.js';
import { NO_NUMBER } from '../formats.js';
import { buildFrame } from '../frame.js';
import { clearMessages, showError, showSuccess } from '../messages.js';
import { readJson, sendJson } from '../net.js';
import { saveBar } from '../settings-page.js';
import { SCHEDULE } from '../texts.js';
import { timeZones } from '../time-zones.js';
import { DAYS, addPoint, changePoint, copyDay, deletePoint, freeTime, isTaken, limitedTarget, readWeek, sortDay } from '../week.js';

const TARGET_LIMITS = { min: 5, max: 30, step: 0.5 };
const WARM_C = 19.5;
const CUSTOM_TARGET_C = 20;
const ZONES = timeZones().map(({ name, rule }, index) => ({ id: index + 1, name, rule })); // the thermostat counts from 1
const FIELDS = [{ name: 'enabled', kind: 'switch' }, { name: 'zone', kind: 'choice' }, { name: 'week', kind: 'text' }];

const { main } = buildFrame('schedule');
const unsaved = notSavedNotice(['schedule', 'scheduleEn', 'tz', 'tzId']);
let day = DAYS[0];
let limits = null; // of the room temperature, set on the Heating page
load();
unsaved.check();

async function load() {
  let stored;
  try {
    [stored, limits] = await Promise.all([readJson('/schedule-state'), readLimits()]);
  } catch (error) {
    main.replaceChildren(banner('danger', SCHEDULE.loadFailed(error.message)));
    return;
  }
  show(stored);
}

/** Without an answer there are no hints. */
async function readLimits() {
  if (!FIXES.tellTargetLimits) return null;
  const settings = await readJson('/config-state').catch(() => null);
  return settings && { lowest: settings.roomSpMin, highest: settings.roomSpMax };
}

/** The text of a week, the same for weeks with the same points, however they are written. */
const weekText = text => JSON.stringify(readWeek(text));
const valuesOf = ({ enabled, tz_id: zone, schedule }) => ({ enabled, zone, week: weekText(schedule) });

function show(stored) {
  const form = new FormState(FIELDS, valuesOf(stored));
  const week = {
    get value() { return JSON.parse(form.value('week')); },
    set value(value) { form.set({ week: JSON.stringify(value) }); },
  };
  main.replaceChildren(
    unsaved.element, general(form), dayButtons(form, week), dayCard(form, week),
    el('div', { class: 'day-actions' },
      button(SCHEDULE.add, { onclick: () => askForPoint(week) }), button(SCHEDULE.copy, { onclick: () => askForDays(week) })),
    saveBar(form, { text: SCHEDULE.save, send }));
}

/** Resolves to true for the stored week, false for the one of this page, undefined if it was closed. */
const askWhichWeek = () => openDialog({
  title: SCHEDULE.clash.title,
  content: el('p', { class: 'dialog-text', text: SCHEDULE.clash.text }),
  buttons: close => [
    button(SCHEDULE.clash.stored, { kind: 'second', onclick: () => close(true) }),
    button(SCHEDULE.clash.own, { kind: 'danger', onclick: () => close(false) }),
  ],
});

/**
 * Before a week that was changed here is sent (decision 73): if it was changed elsewhere too, a person says which one counts.
 * Resolves to false if nothing is to be sent.
 */
async function settleWeek(form) {
  const values = valuesOf(await readJson('/schedule-state'));
  const isClash = form.isChanged('week') && ![form.loadedValue('week'), form.value('week')].map(weekText).includes(values.week);
  if (isClash) {
    const takesStored = await askWhichWeek();
    if (takesStored === undefined) return false;
    // The week as it is now: the question takes the focus from a time field, and that sorts the day.
    if (takesStored) form.reload(values, new Map([['week', form.value('week')]]));
  }
  return form.changedNames.length > 0; // a person can also have discarded everything while it was read
}

/** The switch and the week go along only if they were changed here; the zone always, because its stored rule may be an old one (B99). */
async function send(form) {
  const ownOnly = FIXES.sendOwnScheduleChanges;
  if (ownOnly && form.isChanged('week') && !await settleWeek(form)) return;
  const sent = form.changes();
  const isSent = name => !ownOnly || sent.has(name);
  const zone = ZONES.find(({ id }) => id === form.value('zone'));
  await sendJson('/save-schedule', {
    ...(isSent('enabled') && { skd_en: form.value('enabled') }), ...(isSent('week') && { skd: form.value('week') }),
    ...(zone && { tz_id: zone.id, tz: zone.rule }),
  });
  showSuccess(SCHEDULE.saved);
  unsaved.checkLater();
  if (FIXES.scheduleStaysOpen) {
    form.accept(sent);
    await showAsStored(form);
    return;
  }
  // The original loads the whole page again here: Monday is chosen and the message is gone at once (B128).
  day = DAYS[0];
  await load();
  clearMessages();
}

/** After saving: the values as the thermostat has them now. If they cannot be read, or a person has gone on changing, the page stays as it is. */
async function showAsStored(form) {
  const stored = await readJson('/schedule-state').catch(() => null);
  if (stored && form.changedNames.length === 0) show(stored);
}

/** Shows the present values now and after every change. */
function follow(form, update) {
  update();
  form.onChange(update);
}

function general(form) {
  const enabled = switchControl({ label: SCHEDULE.enabled, onInput: value => form.set({ enabled: value }) });
  const zone = listField({ id: 'zone', options: ZONES.map(({ id, name }) => [id, name]), onInput: value => form.set({ zone: value }) });
  follow(form, () => {
    enabled.show(form.value('enabled'));
    zone.show(form.value('zone'));
  });
  return card(
    row({ label: SCHEDULE.enabled, hint: SCHEDULE.enabledHint }, enabled.element),
    el('div', { class: 'row stacked' }, rowLabel(SCHEDULE.timeZone, '', 'zone'), zone.element));
}

function dayButtons(form, week) {
  const counts = DAYS.map(() => el('span', { class: 'day-points' }));
  const buttons = DAYS.map((name, index) => el('button', { class: 'day', type: 'button', onclick: () => choose(name) }, el('span', { text: SCHEDULE.days[name] }), counts[index]));
  function choose(name) {
    day = name;
    form.set({});
  }
  follow(form, () => DAYS.forEach((name, index) => {
    const { length } = week.value[name];
    setText(counts[index], length ? SCHEDULE.points(length) : NO_NUMBER);
    buttons[index].setAttribute('aria-pressed', String(name === day));
  }));
  return el('div', { class: 'days', role: 'group', 'aria-label': SCHEDULE.dayGroup }, buttons);
}

/** The points of the chosen day. The rows are built again only when another day, another time or another number of points is shown. */
function dayCard(form, week) {
  const element = card();
  let drawn;
  let steppers;
  let hints;
  let keepRows = false;
  function changeInPlace(index, change) {
    keepRows = true;
    week.value = changePoint(week.value, day, index, change);
    keepRows = false;
  }
  follow(form, () => {
    const points = week.value[day];
    const wanted = JSON.stringify([day, points.map(point => point.t)]);
    if (keepRows) drawn = wanted;
    if (wanted !== drawn) {
      drawn = wanted;
      steppers = points.map((point, index) => stepper({
        ...TARGET_LIMITS, label: SCHEDULE.temperature, unit: '°', onInput: v => { week.value = changePoint(week.value, day, index, { v }); },
      }));
      hints = points.map(() => el('div', { class: 'row-hint limit' }));
      element.replaceChildren(...points.flatMap((point, index) => [pointRow(week, point, index, steppers[index], changeInPlace), hints[index]]));
      if (!points.length) element.append(el('div', { class: 'day-empty' }, SCHEDULE.empty.map(text => el('div', { text }))));
    }
    points.forEach((point, index) => {
      steppers[index].show(point.v ?? 0);
      const counted = limitedTarget(point.v, limits);
      hints[index].hidden = counted === null;
      if (counted !== null) setText(hints[index], SCHEDULE.limited(counted, counted < point.v));
    });
  });
  return element;
}

function pointRow(week, point, index, target, changeInPlace) {
  const time = el('input', { class: 'field time', type: 'time', 'aria-label': SCHEDULE.time, value: point.t });
  const remove = el('button', { class: 'delete', type: 'button', 'aria-label': SCHEDULE.delete, onclick: () => { week.value = deletePoint(week.value, day, index); } }, icon('trash', 17));
  const element = el('div', { class: `row point ${FIXES.wrapNarrowPoints ? 'wraps' : ''}`.trim() }, time, el('div', { class: 'point-tools' }, target.element, remove));
  if (FIXES.sortTimesAfterEditing) sortWhenLeft(week, index, { element, time, changeInPlace });
  else time.addEventListener('change', () => { week.value = sortDay(changePoint(week.value, day, index, { t: time.value }), day); });
  return element;
}

/**
 * The browser reports a new time after each digit. So the row stays where it is until the focus leaves it (the field alone would be
 * too early: the row would move away under a finger on "+"). An empty time or one that exists gives way to the old one (B101).
 */
function sortWhenLeft(week, index, { element, time, changeInPlace }) {
  let kept = time.value;
  const isFree = () => !isTaken(week.value[day], time.value, index);
  time.addEventListener('change', () => changeInPlace(index, { t: time.value && isFree() ? time.value : kept }));
  time.addEventListener('blur', () => {
    if (time.value === kept) return;
    if (time.value && isFree()) {
      kept = time.value;
      return;
    }
    if (time.value) showError(SCHEDULE.taken(time.value));
    time.value = kept;
  });
  element.addEventListener('focusout', event => {
    if (!element.contains(event.relatedTarget)) week.value = sortDay(week.value, day);
  });
}

function askForPoint(week) {
  function line(name, point, look, detail) {
    const element = pressable({ class: 'menu-line', role: 'link' }, () => {
      if (FIXES.sortTimesAfterEditing && isTaken(week.value[day], point.t)) showError(SCHEDULE.taken(point.t));
      else week.value = addPoint(week.value, day, point);
      element.closest('dialog').close();
    }, look, el('span', { class: 'grow' }, el('span', { text: name }), detail && el('span', { class: 'row-hint', text: detail })));
    return element;
  }
  openDialog({
    title: SCHEDULE.add,
    content: [
      SCHEDULE.presets.map(([name, t, v]) => line(name, { t, v }, v >= WARM_C ? iconBox('flame', 'heat') : iconBox('clock'), SCHEDULE.preset(t, v))),
      line(SCHEDULE.custom, { t: freeTime(week.value[day]), v: CUSTOM_TARGET_C }, iconBox('plus')),
    ],
  });
}

const isChecked = box => box.getAttribute('aria-checked') === 'true';

async function askForDays(week) {
  const toggle = box => box.setAttribute('aria-checked', String(!isChecked(box)));
  const boxes = DAYS.map(name => {
    const box = pressable({ class: 'check', role: 'checkbox', 'aria-checked': 'false', 'aria-label': FIXES.dayNamesReact && SCHEDULE.days[name] }, () => toggle(box));
    return box;
  });
  const line = (name, index) => el('div', {
    class: 'day-line', onclick: FIXES.dayNamesReact && (event => { if (!boxes[index].contains(event.target)) toggle(boxes[index]); }),
  }, boxes[index], SCHEDULE.days[name]);
  const targets = await openDialog({
    title: SCHEDULE.copyTitle,
    content: DAYS.map(line),
    buttons: close => button(SCHEDULE.copyAction, { kind: 'main', onclick: () => close(DAYS.filter((name, index) => isChecked(boxes[index]))) }),
  });
  if (targets) week.value = copyDay(week.value, day, targets);
}
