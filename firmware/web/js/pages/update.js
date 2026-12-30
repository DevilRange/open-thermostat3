// Firmware update (spec 03e, 6.9): progress of a running installation, and the software of the STM32.
// Ours can also be updated from a file and has another field for files (docs/features/F08-update-from-file.md).
import { button, card, openedSection, row, rowLabel, rowValue, sectionTitle } from '../blocks.js';
import { ask } from '../dialog.js';
import { el, setText } from '../dom.js';
import { fileField } from '../file-field.js';
import { HEAD_BYTES, chipFileFault } from '../firmware-file.js';
import { FIXES } from '../fixes.js';
import { buildFrame } from '../frame.js';
import { block, followInstallation, installing, onFailure, readUpdateState, waitsForInstallation } from '../installation.js';
import { showError, showSuccess } from '../messages.js';
import { HttpError, reasonOf, request } from '../net.js';
import { UPDATE, VERSION } from '../texts.js';
import { CHIP, FROM_FILE } from '../texts-update.js';
import { previousRow, showNotices, thermostatSection } from '../update-from-file.js';

const LARGEST_BYTES = 65536;
const LOOK_AGAIN_MS = 2000;

const { main } = buildFrame('update');
const image = FIXES.updateFromFile ? fileField({ id: 'image', label: UPDATE.image, hint: UPDATE.imageHint, onChoose: checkChipFile }) : imageAsOriginal();
const flashRow = row({ label: UPDATE.flash, hint: ' ' }, waitsForInstallation(button(UPDATE.upload, { small: true, onclick: upload })));
const flashHint = flashRow.querySelector('.row-hint');
flashHint.hidden = true;
const versions = card(row({ label: UPDATE.installed }, rowValue(VERSION)));

if (FIXES.updateFromFile) buildPage();
else main.append(versions, installing, sectionTitle(UPDATE.chip), card(image.element, flashRow));
followInstallation();

function buildPage() {
  const notices = el('div', { class: 'banners' });
  const stateRead = readUpdateState().catch(() => null);
  let previous;
  main.append(
    notices, versions, installing, ...thermostatSection(stateRead),
    sectionTitle(UPDATE.chip),
    card(el('div', { class: 'row' }, el('div', { class: 'chip-note', text: CHIP.note })), openedSection(CHIP.open, image.element, flashRow)));
  function useState(state) {
    if (!state) return;
    previous?.remove();
    previous = state.previous && previousRow(state.previous);
    if (previous) versions.append(previous);
    showNotices(notices, state);
    if (state.looking) setTimeout(readAgain, LOOK_AGAIN_MS); // just started: what is in the other slot is not known yet
  }
  const readAgain = () => readUpdateState().then(useState, () => {});
  stateRead.then(useState);
  onFailure(readAgain); // a failure while writing has destroyed the previous version
}

/** The original's field: its button at the top edge of the box, the label in two lines and the hint beside it. */
function imageAsOriginal() {
  const input = el('input', { class: 'field text file', type: 'file', accept: '.bin', id: 'image' });
  return { input, element: el('div', { class: 'row stacked file-row' }, rowLabel(UPDATE.image, UPDATE.imageHint, 'image'), input) };
}

/** Shows at the field if the file is not for the STM32. Returns the reason, or '' if it can be sent. */
async function checkChipFile(file) {
  image.refuse('');
  if (!file || file.size > LARGEST_BYTES) return ''; // both have their message when "Upload…" is pressed, as in the original
  let reason;
  try {
    reason = CHIP[chipFileFault(new Uint8Array(await file.slice(0, HEAD_BYTES).arrayBuffer()))] ?? '';
  } catch {
    if (image.input.files[0] === file) image.forget();
    return FROM_FILE.unreadable;
  }
  if (image.input.files[0] === file) image.refuse(reason);
  return reason;
}

function showHint(text) {
  flashHint.hidden = false;
  setText(flashHint, text);
}

/** A refusal (4xx) comes before the first step; after any other fault the STM32 can be without a program (B112). */
const mayBeErased = error => !(error instanceof HttpError && error.response.status < 500);

async function upload() {
  const [file] = image.input.files;
  if (!file) return showError(UPDATE.chooseFirst);
  if (file.size > LARGEST_BYTES) return showError(UPDATE.tooLarge);
  const reason = FIXES.updateFromFile && await checkChipFile(file);
  if (reason) return showError(reason);
  if (!await ask({ title: UPDATE.flashTitle, text: UPDATE.flashText, action: UPDATE.flashAction })) return undefined;
  block(true); // two uploads at once could leave the STM32 without working software
  showHint(UPDATE.uploading);
  try {
    // Without a type the browser would name the one it guesses from the file's name, and ours takes only this one (F08, 8).
    const headers = FIXES.updateFromFile ? { 'Content-Type': 'application/octet-stream' } : {};
    const answer = await request('/fw-upload-stm', { method: 'POST', headers, body: file });
    showHint(await answer.text() || UPDATE.uploaded);
    return showSuccess(UPDATE.flashed);
  } catch (error) {
    flashHint.hidden = true;
    if (FIXES.tellUploadCanBeRepeated && mayBeErased(error)) showHint(UPDATE.uploadAgain); // stays, unlike the message
    return showError(UPDATE.uploadFailed(await reasonOf(error)));
  } finally {
    block(false);
  }
}
