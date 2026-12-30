// Building blocks that all pages use (spec 03e, 3.2). Input controls are in controls.js.
import { el, icon, setText } from './dom.js';
import { FRAME, SETTINGS } from './texts.js';

const BANNER_ICONS = { danger: 'alert-triangle', warning: 'alert-triangle', info: 'info' };

export const sectionTitle = text => el('h2', { class: 'section-title', text });
export const card = (...rows) => el('div', { class: 'card' }, rows);
export const cardNote = text => el('p', { class: 'card-note', text });
export const foot = text => el('footer', { class: 'foot', text });

/** kind: main, second or danger. */
export function button(text, { kind = 'second', small = false, onclick, disabled } = {}) {
  return el('button', { class: `button ${kind}${small ? ' small' : ''}`, type: 'button', onclick, disabled, text });
}

/** With labelFor, the id of a field, label and hint together are the field's name. */
export function rowLabel(label, hint, labelFor) {
  return el(labelFor ? 'label' : 'div', { class: 'row-label', for: labelFor }, el('span', { text: label }), hint && el('span', { class: 'row-hint', text: hint }));
}

/** A row with a label and anything at its right. look: '', wrapped, stacked, danger, or several. */
export function row({ label, hint, look = '' }, ...contents) {
  return el('div', { class: `row ${look}`.trim() }, rowLabel(label, hint), contents);
}

export const rowValue = text => el('div', { class: 'row-value', text });

export function linkRow({ label, hint, href, iconName, tone = '' }) {
  return el('a', { class: 'row', href },
    iconName && iconBox(iconName, tone), rowLabel(label, hint), icon('chevron-right', 16));
}

export function iconBox(name, tone = '') {
  return el('span', { class: `icon-box ${tone && `tone-${tone}`}`.trim() }, icon(name, 18));
}

/** A section that opens and closes; closed at first. */
export function openedSection(title, ...rows) {
  return el('details', {}, el('summary', {}, el('span', { text: title }), icon('chevron-down', 16)), rows);
}

export const advanced = (...rows) => openedSection(SETTINGS.advanced, ...rows);

/** Card of status rows. */
export const statusCard = (...rows) => el('div', { class: 'card', role: 'list' }, rows);

/** One line of a status card. set(value, tone) changes it; tones: ok, heat, water, manual, idle, off, fault or none. */
export function statusRow(label, value = '', tone = '') {
  const text = el('span', { class: 'tabular', text: value });
  const element = el('div', { class: 'status-row', role: 'listitem' },
    el('span', { class: 'status-label', text: label }), el('span', { class: 'status-value' }, text));
  function set(newValue, newTone = '') {
    setText(text, newValue);
    if (newTone) element.dataset.tone = newTone;
    else delete element.dataset.tone;
  }
  set(value, tone);
  return { element, set };
}

/** tone: danger, warning or info. button: an element; onClose adds the close button. */
export function banner(tone, text, { button: action, onClose } = {}) {
  const element = el('div', { class: 'banner', 'data-tone': tone, role: tone === 'danger' ? 'alert' : 'status' },
    icon(BANNER_ICONS[tone], 18), el('span', { class: 'banner-text', text }), action,
    onClose && el('button', { class: 'banner-close', type: 'button', 'aria-label': FRAME.dismiss, onclick: () => { element.remove(); onClose(); } }, icon('x', 16)));
  return element;
}

export function progressBar() {
  const filled = el('div', {});
  const element = el('div', { class: 'progress' }, filled);
  return { element, set: percent => { filled.style.width = `${percent}%`; } };
}

/** Lets a changed row shine for a moment. */
export function flash(element) {
  element.classList.remove('flash');
  void element.offsetWidth; // starts the animation again if it is still running
  element.classList.add('flash');
}
