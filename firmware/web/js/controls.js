// Input controls (spec 03e, 3.2). Each function returns { element, show }: show(value) puts a value in, onInput(value)
// is called when the person changes it. id: the row has a <label> for the field; label: name for screen readers without one.
import { el, icon, pressable, setText } from './dom.js';
import { SETTINGS } from './texts.js';

const TENTHS = 10;

function inputField(properties, onInput) {
  const element = el('input', { ...properties, oninput: () => onInput(element.value) });
  function show(value) {
    if (element.value !== value) element.value = value; // setting it always would move the cursor while typing
  }
  return { element, show };
}

/** width: '', wide or widest; tests/web/browser_test.py checks that every allowed value fits. */
export function numberField({ id, min, max, step, width = '', onInput }) {
  return inputField({ class: `field number ${width}`.trim(), type: 'number', inputmode: 'decimal', min, max, step: step ?? 'any', id }, onInput);
}

export function textField({ id, placeholder, onInput }) {
  return inputField({ class: 'field text', type: 'text', placeholder, autocomplete: 'off', spellcheck: 'false', id }, onInput);
}

/** renameButton: the button also changes its name to "Hide password" (only on the login page). */
export function passwordField({ id, placeholder, renameButton = false, autocomplete = 'new-password', onInput }) {
  const field = inputField({ class: 'field text', type: 'password', placeholder, autocomplete, id }, onInput);
  const button = el('button', { type: 'button', 'aria-label': SETTINGS.showPassword, onclick: toggle }, icon('eye', 18));
  function toggle() {
    const shown = field.element.type === 'password';
    field.element.type = shown ? 'text' : 'password';
    button.replaceChildren(icon(shown ? 'eye-off' : 'eye', 18));
    if (renameButton) button.setAttribute('aria-label', shown ? SETTINGS.hidePassword : SETTINGS.showPassword);
  }
  return { element: el('div', { class: 'password' }, field.element, button), input: field.element, show: field.show };
}

/** options: [[value, text], ...]. short: the small list inside a row. */
export function listField({ id, label, options, retired = [], short = false, onInput }) {
  let offered = options;
  const lines = () => offered.map(([, text]) => el('option', { text }));
  const element = el('select', { class: `field list ${short ? 'short' : 'text'}`, id, 'aria-label': label, onchange: () => onInput(offered[element.selectedIndex][0]) }, lines());
  function show(value, stored) {
    offered = [...options, ...retired.filter(([old]) => old === stored)];
    if (element.options.length !== offered.length) element.replaceChildren(...lines());
    const index = offered.findIndex(option => option[0] === value);
    if (element.selectedIndex !== index) element.selectedIndex = index; // setting it always would make the browser lay out the page again
  }
  return { element, show };
}

export function switchControl({ label, onInput }) {
  const element = pressable({ class: 'switch', role: 'switch', 'aria-checked': 'false', 'aria-label': label },
    () => onInput(element.getAttribute('aria-checked') !== 'true'));
  return { element, show: value => element.setAttribute('aria-checked', String(value)) };
}

/** A box to tick with its text, for questions. The text can be pressed too. hintOf: gives the line below for ticked or not. */
export function checkLine(text, hintOf) {
  const isChecked = () => box.getAttribute('aria-checked') === 'true';
  const hint = el('span', { class: 'row-hint', text: hintOf(false) });
  function toggle() {
    box.setAttribute('aria-checked', String(!isChecked()));
    setText(hint, hintOf(isChecked()));
  }
  const box = pressable({ class: 'check', role: 'checkbox', 'aria-checked': 'false', 'aria-label': text }, toggle);
  const element = el('div', { class: 'check-line', onclick: event => { if (!box.contains(event.target)) toggle(); } }, box, el('span', {}, text, hint));
  return { element, isChecked };
}

/** options: [[value, text, description], ...]. One stop for Tab, the chosen option; the arrow keys choose the next or the one before, round at the ends. */
export function radioChoice({ label, options, onInput }) {
  const lines = options.map(([value, text, description]) => el('div', { class: 'radio-line', role: 'radio', onclick: () => onInput(value) },
    el('span', { class: 'radio' }), el('span', {}, text, description && el('span', { class: 'radio-hint', text: description }))));
  const element = el('div', { role: 'radiogroup', 'aria-label': label, onkeydown: useKey }, lines);
  function useKey(event) {
    const direction = { ArrowDown: 1, ArrowRight: 1, ArrowUp: -1, ArrowLeft: -1 }[event.key];
    if (!direction) return;
    event.preventDefault();
    const next = (lines.indexOf(document.activeElement) + direction + lines.length) % lines.length;
    onInput(options[next][0]);
    lines[next].focus();
  }
  function show(value) {
    const chosen = options.findIndex(option => option[0] === value);
    lines.forEach((line, index) => {
      line.setAttribute('aria-checked', String(index === chosen));
      line.tabIndex = index === Math.max(chosen, 0) ? 0 : -1;
    });
  }
  return { element, show };
}

/** Segmented choice. options: [[value, text], ...] */
export function segments({ label, options, onInput }) {
  const parts = options.map(([value, text]) => pressable({ class: 'segment', role: 'tab', text }, () => onInput(value)));
  function show(value) {
    options.forEach((option, index) => parts[index].setAttribute('aria-selected', String(option[0] === value)));
  }
  return { element: el('div', { class: 'segments', role: 'tablist', 'aria-label': label }, parts), show };
}

/**
 * − value +. The value is a number, label its name. Keys on the value: arrows as the buttons, Home and End for the limits.
 * A value from elsewhere is shown as it is; the first step brings it to a multiple of the step.
 */
export function stepper({ label, min, max, step, unit = '', onInput }) {
  let present = min;
  const output = el('span', { role: 'spinbutton', tabindex: '0', 'aria-label': label, 'aria-valuemin': min, 'aria-valuemax': max, onkeydown: useKey });
  const choose = value => onInput(Math.min(max, Math.max(min, Math.round(Math.round(value / step) * step * TENTHS) / TENTHS)));
  const move = direction => choose(present + direction * step);
  const lower = el('button', { type: 'button', 'aria-label': SETTINGS.decrease, onclick: () => move(-1) }, '−');
  const raise = el('button', { type: 'button', 'aria-label': SETTINGS.increase, onclick: () => move(1) }, '+');
  function useKey(event) {
    const value = { ArrowUp: present + step, ArrowRight: present + step, ArrowDown: present - step, ArrowLeft: present - step, Home: min, End: max }[event.key];
    if (value === undefined) return;
    event.preventDefault();
    choose(value);
  }
  function show(value) {
    present = value;
    output.textContent = value + unit;
    output.setAttribute('aria-valuenow', value);
    lower.disabled = value <= min;
    raise.disabled = value >= max;
  }
  return { element: el('div', { class: 'stepper' }, lower, output, raise), show };
}
