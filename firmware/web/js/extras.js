// Notices about stored settings (docs/features/F11-moving-in-and-back.md, B2): what could not be saved, and the settings that only ours has, which are stored in a place of their own.
import { banner, button } from './blocks.js';
import { setText } from './dom.js';
import { FIXES } from './fixes.js';
import { n1 } from './formats.js';
import { showError, showSuccess } from './messages.js';
import { readJson, reasonOf, sendJson } from './net.js';
import { FIELDS, NOT_SAVED } from './texts-fields.js';
import { EXTRAS, SETTINGS } from './texts.js';

const CONFIG = '/config-state';
/** The thermostat writes settings about 5 s after a change; only then it knows whether that worked. */
const WRITTEN_AFTER_MS = 8000;
const WIFI = 'wifi'; // in notSaved: the network that the thermostat has joined, no setting of a page

const isKnown = name => Object.hasOwn(NOT_SAVED.names, name) || Object.hasOwn(FIELDS, name);

/** The words for names in /system-status, notSaved; each only once. A name that this page does not know is shown as it is. */
export const labelsOf = names => [...new Set(names.map(name => NOT_SAVED.names[name] ?? FIELDS[name]?.label ?? name))].join(', ');

/** The notice for these names, '' for none. The page does not know why they were not saved. */
export function notSavedText(names) {
  const settings = names.filter(name => name !== WIFI);
  return [settings.length && NOT_SAVED.text(labelsOf(settings), settings.includes('schedule')), names.includes(WIFI) && NOT_SAVED.wifi].filter(Boolean).join(' ');
}

/** names: the settings of this page; without them all are told. element: hidden while everything is saved. */
export function notSavedNotice(names) {
  const element = banner('warning', '');
  element.hidden = true;
  let lost = [];
  const draw = () => setText(element.querySelector('.banner-text'), notSavedText(lost));
  /** status: the answer of /system-status. */
  function show({ notSaved = [] }) {
    lost = FIXES.tellNotSaved ? notSaved.filter(name => !names || names.includes(name)) : [];
    element.hidden = lost.length === 0;
    draw();
    // Only the page Hybrid has the words for its settings loaded.
    if (!lost.every(name => name === WIFI || isKnown(name))) import('./texts-hybrid.js').then(draw, () => {});
  }
  /** Without an answer the notice stays as it is. */
  function check(waitMs = 0) {
    if (FIXES.tellNotSaved) setTimeout(() => readJson('/system-status').then(show, () => {}), waitMs);
  }
  return { element, show, check, checkLater: () => check(WRITTEN_AFTER_MS) };
}

/** config: the answer of /config-state. */
export const areExtrasClosed = config => FIXES.tellClosedExtras && config.extraSettings === 'FAILED';

/** element: hidden while the place can be read and written. show(config) brings it up to date. */
export function closedExtrasNotice() {
  const element = banner('warning', EXTRAS.closed);
  element.hidden = true;
  const show = config => { element.hidden = !areExtrasClosed(config); };
  /** After saving one of these settings. Without an answer the notice stays as it is. */
  function checkLater() {
    if (FIXES.tellClosedExtras) setTimeout(() => readJson(CONFIG).then(show, () => {}), WRITTEN_AFTER_MS);
  }
  return { element, show, checkLater };
}

/**
 * "PID floor 37 °C, burner protection" for { name: value }. A name that this page does not know is shown as it is.
 * bpRest and bpLimit do nothing by themselves: they count only with burnerProt, which has the name for all three.
 */
export function namesInUse({ boostDelta, boostMinutes, bpRest, bpLimit, ...others }) {
  const names = Object.entries(others).map(([name, value]) => {
    if (name === 'pidFloor') return EXTRAS.floor(n1(value));
    return EXTRAS.names[name] ?? name;
  });
  if (boostDelta !== undefined || boostMinutes !== undefined) names.push(EXTRAS.boost(n1(boostDelta ?? 2), boostMinutes ?? 60));
  return names.join(', ');
}

/** Home, at the first start after a visit to the vendor's firmware. onAnswer: called when the person has answered. */
export function backInUseNotice(onAnswer) {
  const buttons = [
    button(EXTRAS.keep, { small: true, onclick: () => answer({}) }), button(EXTRAS.reset, { small: true, onclick: () => answer({ reset: true }) }),
  ];
  const element = banner('info', '', { button: buttons });
  element.classList.add('asking');
  element.hidden = true;
  function show({ backInUse }) {
    const names = namesInUse(backInUse ?? {});
    element.hidden = !(FIXES.tellClosedExtras && names);
    if (!element.hidden) setText(element.querySelector('.banner-text'), EXTRAS.backInUse(names));
  }
  async function answer(body) {
    for (const each of buttons) each.disabled = true;
    try {
      await sendJson('/extras-seen', body);
      element.hidden = true;
      if (body.reset) showSuccess(SETTINGS.saved);
      onAnswer();
    } catch (error) {
      showError(SETTINGS.saveFailed(await reasonOf(error)));
    }
    for (const each of buttons) each.disabled = false;
  }
  return { element, show };
}
