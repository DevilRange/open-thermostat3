// Builds a settings page from a description (spec 03e, 5.3). An example: pages/connect.js.
import { advanced, banner, button, card, cardNote, openedSection, rowLabel, sectionTitle } from './blocks.js';
import { listField, numberField, passwordField, radioChoice, switchControl, textField } from './controls.js';
import { showHelp } from './dialog.js';
import { el, setText } from './dom.js';
import { closedExtrasNotice, notSavedNotice } from './extras.js';
import { FormState } from './form-state.js';
import { buildFrame } from './frame.js';
import { showError, showSuccess } from './messages.js';
import { readJson, reasonOf, sendJson } from './net.js';
import { FIELDS } from './texts-fields.js';
import { SETTINGS } from './texts.js';

const REFUSED = 400;

const isField = item => typeof item === 'object' && 'name' in item;

/** Every field of the page, also those in opened sections. */
function fieldsOf(sections) {
  return sections.flatMap(section => [...(section.rows ?? []), ...(section.more ?? [])]).filter(isField);
}

const isStacked = field => ['text', 'password'].includes(field.kind) || (field.kind === 'choice' && !field.short);

function control(field, id, texts, form) {
  const namedByRow = isStacked(field) && !field.radio;
  const settings = { ...field, id, label: namedByRow ? undefined : texts.label, placeholder: texts.placeholder, onInput: value => form.set({ [field.name]: value }) };
  if (field.kind === 'number') return numberField(settings);
  if (field.kind === 'switch') return switchControl(settings);
  if (field.kind === 'password') return passwordField(settings);
  if (field.kind === 'choice') return field.radio ? radioChoice(settings) : listField(settings);
  return textField(settings);
}

/** The row of one field: label, help, control, unit. field.texts: name in FIELDS if it differs from the field's name. */
export function fieldRow(field, form) {
  const texts = FIELDS[field.texts ?? field.name];
  const id = `field-${field.texts ?? field.name}`;
  const input = control(field, id, texts, form);
  const entry = input.input ?? input.element;
  const help = texts.help && el('button', { class: 'help', type: 'button', 'aria-label': SETTINGS.help(texts.label), onclick: () => showHelp(texts.label, texts.help) }, '?');
  const problem = (field.kind === 'number' || field.check) && el('div', { class: 'row-problem', role: 'alert', hidden: true });
  const update = () => {
    input.show(form.value(field.name), form.loadedValue(field.name));
    if (problem) {
      const text = form.problemOf(field.name);
      problem.hidden = !text;
      setText(problem, text ?? '');
      if (text) entry.setAttribute('aria-invalid', 'true');
      else entry.removeAttribute('aria-invalid');
    }
    if (field.kind === 'password') input.input.placeholder = form.hasStoredPassword(field.name) ? SETTINGS.storedPassword : '';
  };
  update();
  form.onChange(update);
  if (isStacked(field)) {
    // The help button stands inside the label, so it is part of the field's name for screen readers (spec 3.3).
    const head = [rowLabel(texts.label, field.hint ?? texts.hint), help];
    return el('div', { class: 'row stacked' }, field.radio ? el('div', { class: 'row-head' }, head) : el('label', { class: 'row-head', for: id }, head), input.element, problem);
  }
  return el('div', { class: 'row' }, rowLabel(texts.label, texts.hint, field.kind === 'number' && id), help, input.element,
    field.unit && el('span', { class: 'unit', text: field.unit }), problem);
}

/** Leads to the first field that stops the saving; its row says what is wrong. */
function showProblem(form) {
  const field = [...document.querySelectorAll('[aria-invalid="true"]')].find(element => !element.closest('[hidden]'));
  if (!field) { // its row went away with another choice on the page
    showError(SETTINGS.hiddenProblem(FIELDS[form.problemNames[0]].label));
    return;
  }
  const section = field.closest('details');
  if (section) section.open = true;
  field.focus();
}

async function sendChanges(form) {
  const sent = form.changes();
  for (const { address, body } of form.requests()) await sendJson(address, body);
  form.accept(sent);
  showSuccess(SETTINGS.saved);
}

/**
 * Discard and save, visible while something is changed. send(form) sends the changes and tells that they are saved.
 * readAgain() gives the stored values, for a save that the thermostat has refused in part.
 */
export function saveBar(form, { text = SETTINGS.save, send = sendChanges, readAgain } = {}) {
  const save = button(text, { kind: 'main', onclick: saveAll });
  const bar = el('div', { class: 'save-bar', hidden: true }, button(SETTINGS.discard, { onclick: () => form.discard() }), save);
  form.onChange(() => { bar.hidden = form.changedNames.length === 0; });

  async function saveAll() {
    if (!form.check()) {
      showProblem(form);
      return;
    }
    save.disabled = true;
    const sent = form.changes();
    try {
      await send(form);
    } catch (error) {
      // Our thermostat says what it did not take (B111, B157). The original accepts everything, so this needs no switch.
      const refused = error.response?.status === REFUSED;
      showError(SETTINGS.saveFailed(refused ? await reasonOf(error) : error.message));
      if (refused) await readAgain?.().then(values => form.reload(values, sent), () => {}); // without an answer everything stays a change
    }
    save.disabled = false;
  }
  return bar;
}

const readValues = async addresses => Object.assign({}, ...await Promise.all(addresses.map(address => readJson(address))));

/** Shows an element only while the condition holds, for what is on the page, saved or not. */
function showWhile(condition, element, form) {
  if (!condition) return;
  const update = () => { element.hidden = !condition(form); };
  update();
  form.onChange(update);
}

/**
 * page: name in PAGE_TITLES; loads: addresses whose answers together are the values;
 * sections: [{ title, note, rows, more, moreTitle, moreWhen, when }]. rows and more (the opened section, "Advanced" without moreTitle; moreWhen(form, values): while it is there)
 * hold fields of form-state.js with the extras of the controls (min, max, whole, step, unit, width, options, radio, short, texts, when; isExtra: only ours has it; storedAs: name in notSaved of /system-status, if it differs)
 * and functions that get { form, values, rowOf, extras } and return an element, or { build, when }. A field with build draws its row itself.
 * alsoStored: more names in notSaved that belong to this page.
 * Returns { form, values, main, rowOf } or null if loading failed. rowOf(name) is the row of a field, for flash().
 */
export async function buildSettingsPage({ page, loads, sections, alsoStored = [] }) {
  const { main } = buildFrame(page);
  let values;
  try {
    values = await readValues(loads);
  } catch (error) {
    main.append(banner('danger', SETTINGS.loadFailed(error.message)));
    return null;
  }
  const fields = fieldsOf(sections);
  const form = new FormState(fields, values);
  const extras = closedExtrasNotice();
  const unsaved = notSavedNotice([...fields.map(field => field.storedAs ?? field.name), ...alsoStored]);
  const namesOfExtras = fields.filter(field => field.isExtra).map(field => field.name);
  const rowElements = new Map();
  const context = { form, values, main, extras, unsaved, rowOf: name => rowElements.get(name) };

  function buildRow(item) {
    const build = item.build ?? (isField(item) ? null : item);
    const element = build ? build(context) : fieldRow(item, form);
    if (isField(item)) rowElements.set(item.texts ?? item.name, element);
    showWhile(item.when, element, form);
    return element;
  }

  function buildSection({ title, note, rows = [], more, moreTitle, moreWhen, when }) {
    const opened = more && (moreTitle ? openedSection(moreTitle, ...more.map(buildRow)) : advanced(...more.map(buildRow)));
    if (more) showWhile(moreWhen && (now => moreWhen(now, values)), opened, form);
    const element = el('section', {}, title && sectionTitle(title), card(...rows.map(buildRow), opened), note && cardNote(note));
    showWhile(when, element, form);
    return element;
  }

  async function send() {
    const hasExtras = form.changedNames.some(name => namesOfExtras.includes(name));
    await sendChanges(form);
    if (hasExtras) extras.checkLater();
    unsaved.checkLater();
  }

  async function readAgain() {
    const stored = await readValues(loads);
    extras.show(stored);
    return stored;
  }

  if (namesOfExtras.length) {
    extras.show(values);
    main.append(extras.element);
  }
  unsaved.check();
  main.append(unsaved.element, ...sections.map(buildSection), saveBar(form, { send, readAgain }));
  return context;
}
