// Update from a file (docs/features/F08-update-from-file.md, 2): what is in it, its installation, the way back, and the notices about it.
import { banner, button, card, cardNote, row, rowValue, sectionTitle } from './blocks.js';
import { ask, oneAtATime } from './dialog.js';
import { el, setText } from './dom.js';
import { fileField } from './file-field.js';
import { HEAD_BYTES, SLOT_BYTES, compareWith, readThermostatFile } from './firmware-file.js';
import { n1 } from './formats.js';
import { UploadLost, followOther, followSending, readUpdateState, showRestart, waitsForInstallation } from './installation.js';
import { showError } from './messages.js';
import { readRepeatedly, reasonOf, refusalOf, request, sendJson } from './net.js';
import { SYSTEM, UPDATE, VERSION } from './texts.js';
import { FROM_FILE, LOST, NOTICES, REFUSED } from './texts-update.js';
import { askBeforeVendors } from './way-back.js';

const MEGABYTE = 1024 * 1024;
const TRIAL_PERIOD_MS = 10000;
const sizeText = bytes => FROM_FILE.size(n1(bytes / MEGABYTE));

/** Why a file is not taken, for a person; undefined for a code without a text. */
function refusal({ code, project }, slot) {
  const text = REFUSED[code];
  return typeof text === 'function' ? text(code === 'size' ? sizeText(slot) : project) : text;
}

/** If the thermostat refuses early, a browser often sees only that the connection was cut. Then the thermostat has given the code of the reason. */
async function uploadFault(error, slot) {
  if (!(error instanceof UploadLost)) return reasonOf(error);
  const text = refusal(error, slot);
  return text ? `${text} ${FROM_FILE.nothingChanged}` : FROM_FILE.connectionLost;
}

/** Returns the address for the file, or null if it is not to be installed. */
async function askForAddress({ version, isVendors }, state) {
  const action = FROM_FILE.installAction;
  if (isVendors) {
    const choice = await askBeforeVendors({ title: FROM_FILE.vendorTitle, action });
    return choice && (choice.removeExtras ? '/fw-upload?removeExtras=1' : '/fw-upload');
  }
  const text = FROM_FILE.installText(state?.installed.version ?? VERSION);
  const agreed = await ask({ title: FROM_FILE.installTitle(version), text: state?.previous?.vendor ? `${text} ${FROM_FILE.replacesVendors}` : text, action });
  return agreed ? '/fw-upload' : null;
}

async function install(file, contents, state) {
  const address = await askForAddress(contents, state);
  if (!address) return;
  try {
    await followSending(() => request(address, { method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: file }));
  } catch (error) {
    showError(UPDATE.uploadFailed(await uploadFault(error, state?.slot ?? SLOT_BYTES)));
    if ((error.code ?? (await refusalOf(error)).error) === 'busy') followOther();
  }
}

/** A version that did not pass its trial, removed or kept for want of another one. One that was left with "Go back…" does not count. */
const hasFailed = last => ['returned', 'kept'].includes(last?.result) && last.reason !== 'user';

/** What is in the file, as rows of the card. state: the answer of /ota-state, or null. */
function factRows(contents, size, state, installButton) {
  const compared = compareWith(state?.installed, contents);
  const wasRemoved = hasFailed(state?.last) && state.last.build === contents.build;
  return [
    row({ label: FROM_FILE.version }, rowValue(contents.version)),
    row({ label: FROM_FILE.built }, rowValue(contents.built)),
    row({ label: FROM_FILE.bytes }, rowValue(sizeText(size))),
    row({ label: FROM_FILE.backup, hint: FROM_FILE.backupHint },
      el('a', { class: 'button second small', href: '/download-config', download: SYSTEM.backupFile, text: SYSTEM.download })),
    wasRemoved && el('div', { class: 'row' }, banner('warning', FROM_FILE.triedBefore)),
    row({ label: FROM_FILE.compared[compared], hint: compared === 'older' && FROM_FILE.olderHint }, installButton),
  ].filter(Boolean);
}

/**
 * A file that was written anew since it was chosen: Chrome cannot read it any more. Firefox reads the new one, up to the length of the
 * old one, and would wait without end for the rest of a shorter one. So its last byte must be there too.
 */
async function readHead(file) {
  const [head, end] = await Promise.all([file.slice(0, HEAD_BYTES), file.slice(-1)].map(part => part.arrayBuffer()));
  return file.size && !end.byteLength ? null : new Uint8Array(head);
}

const isEqual = (bytes, others) => bytes.length === others.length && bytes.every((byte, index) => byte === others[index]);

/** The section as a list of elements. stateRead: promise of the first answer of /ota-state, or of null if there is none. */
export function thermostatSection(stateRead) {
  const field = fileField({ id: 'firmware', label: FROM_FILE.field, hint: FROM_FILE.fieldHint(sizeText(SLOT_BYTES)), onChoose: () => showFile() });
  const box = card(field.element);
  const note = el('div', { hidden: true }, cardNote(FROM_FILE.noPassword));
  note.firstChild.append(' ', el('a', { class: 'link', href: '/system', text: FROM_FILE.toSystem }));
  let rows = [];
  let shownFacts = ''; // what the rows were made from
  let shownHead; // the bytes they were read from
  const installButton = waitsForInstallation(button(FROM_FILE.install, { small: true, onclick: oneAtATime(start) }));

  /** The rows below the field; none without arguments. The same facts again change nothing, so that the button keeps the focus. */
  function showRows(contents, size, state) {
    const facts = JSON.stringify([contents, size, state]);
    if (facts === shownFacts) return;
    shownFacts = facts;
    for (const old of rows) old.remove();
    rows = contents ? factRows(contents, size, state, installButton) : [];
    box.append(...rows);
  }

  /** Shows what is in the chosen file. before: what its head must still be. Returns { file, contents, state } if it can be installed. */
  async function showFile(before) {
    const [file] = field.input.files;
    field.refuse('');
    if (!file) return showRows();
    const [head, state] = await Promise.all([readHead(file).catch(() => null), readUpdateState().catch(() => stateRead)]);
    if (field.input.files[0] !== file) return undefined; // another one was chosen meanwhile
    if (!head || (before && !isEqual(head, before))) {
      field.forget();
      return showRows();
    }
    const slot = state?.slot ?? SLOT_BYTES;
    const contents = readThermostatFile(head, file.size, slot);
    if (contents.code) {
      field.refuse(refusal(contents, slot));
      return showRows();
    }
    showRows(contents, file.size, state);
    shownHead = head;
    return { file, contents, state };
  }

  /** The file is read again: it may have been written anew since it was chosen. */
  async function start() {
    const chosen = await showFile(shownHead);
    if (chosen) await install(chosen.file, chosen.contents, chosen.state);
  }

  stateRead.then(state => {
    if (!state) return;
    setText(field.element.querySelector('.row-hint'), FROM_FILE.fieldHint(sizeText(state.slot)));
    note.hidden = state.password;
  });
  return [sectionTitle(FROM_FILE.title), box, note];
}

/** Row of the first card for the version in the other slot. */
export function previousRow({ version, vendor }) {
  const action = FROM_FILE.goBackAction;
  async function goBack() {
    const choice = vendor ? await askBeforeVendors({ title: FROM_FILE.goBackVendorTitle, action })
      : await ask({ title: FROM_FILE.goBackTitle(version), text: FROM_FILE.goBackText, action });
    if (!choice) return;
    try {
      await sendJson('/ota-back', choice.removeExtras ? { removeExtras: true } : {});
      showRestart(FROM_FILE.goingBack);
    } catch (error) {
      showError(FROM_FILE.goBackFailed(await reasonOf(error)));
    }
  }
  return row({ label: FROM_FILE.previous, hint: vendor ? FROM_FILE.previousVendorHint : FROM_FILE.previousHint }, rowValue(version),
    waitsForInstallation(button(FROM_FILE.goBack, { small: true, onclick: oneAtATime(goBack) })));
}

/** What there is to say about the last update until it is closed, or ''. last.lost: what answered before it and does not since. */
function lastNotice({ last, previous }) {
  if (!last || last.seen) return '';
  if (hasFailed(last)) return NOTICES[last.result](last);
  const lost = last.result === 'confirmed' ? (last.lost ?? []).filter(name => Object.hasOwn(LOST, name)).map(name => LOST[name]) : [];
  return lost.length ? [NOTICES.lost(lost), previous && NOTICES.wayBack].filter(Boolean).join(' ') : '';
}

function noticeBanners(state) {
  const { installed, trial, rollback } = state;
  const told = lastNotice(state);
  return [
    trial > 0 && banner('info', NOTICES.trial(installed.version)),
    told && banner('warning', told, { onClose: () => { sendJson('/ota-seen', {}).catch(() => {}); } }),
    rollback === false && banner('warning', NOTICES.noReturn),
  ].filter(Boolean);
}

let stopAsking;

/** Fills the place above the first card. During a trial it asks again, until the version is confirmed or the old one is back. */
export function showNotices(place, state) {
  stopAsking?.(); // of the call before: one round of questions is enough
  place.replaceChildren(...noticeBanners(state));
  if (!state.trial) return;
  stopAsking = readRepeatedly('/ota-state', TRIAL_PERIOD_MS, answer => {
    if (answer.installed.build !== state.installed.build) location.reload(); // this page belongs to the version that was removed
    if (answer.trial) return;
    stopAsking();
    place.replaceChildren(...noticeBanners(answer));
  });
}
