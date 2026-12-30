// The card "Installing" of the page Firmware update (spec 03e, 6.9), and what has to wait meanwhile.
// With the switch updateFromFile it also follows an upload from this page and waits for the restart (docs/features/F08-update-from-file.md, 2).
import { card, progressBar, sectionTitle } from './blocks.js';
import { el, setText } from './dom.js';
import { FIXES } from './fixes.js';
import { showError } from './messages.js';
import { HttpError, isAnswering, readJson, request } from './net.js';
import { UPDATE } from './texts.js';
import { FROM_FILE, REFUSED } from './texts-update.js';

const AGAIN_MS = 1500;
const NO_ANSWER_AGAIN_MS = 3000;
const RELOAD_MS = 8000;
const ANSWER_LIMIT_MS = 2500;
const LONG_WAIT_MS = 120000;
const RECEIVED_PERCENT = 50; // from here on the thermostat has the whole file

const progress = progressBar();
const value = el('span', { class: 'row-value tabular' });
const note = el('div', { class: 'progress-note' });
export const installing = el('section', { hidden: true }, sectionTitle(UPDATE.installing),
  card(el('div', { class: 'row' }, progress.element, value), el('div', { class: 'row' }, note)));

const buttons = [];
let isBlocked = false;
let isSending = false;
let seenRunning = false;
let round = 0;
let first; // the answer of /ota-state when this page read it for the first time
let useFailure = () => {};
let latest = ''; // the last answer of /ota-progress

/** The connection broke while a file was sent. code: why the thermostat has not taken it, if it says so. */
export class UploadLost extends Error {
  constructor(code) {
    super(code);
    this.code = code;
  }
}

/** A button that must not start anything while something is installed. */
export function waitsForInstallation(button) {
  buttons.push(button);
  button.disabled = isBlocked;
  return button;
}

export function block(blocked) {
  isBlocked = blocked;
  for (const button of buttons) button.disabled = blocked;
}

/** use() is called after each installation that failed. */
export function onFailure(use) {
  useFailure = use;
}

/** The answer of /ota-state. */
export async function readUpdateState() {
  const state = await readJson('/ota-state', ANSWER_LIMIT_MS);
  first ??= state;
  return state;
}

/**
 * Whether something was installed since this page was loaded: another build (two of them can have the same number), or the same one again, which is then on trial.
 * If the first state is not known: yes, then the page loads again and is right.
 */
async function isReplaced() {
  const before = first;
  const now = await readUpdateState();
  return now.installed.build !== before?.installed.build || (now.trial > 0 && !before.trial);
}

function show(percent, text, line) {
  installing.hidden = false;
  progress.set(percent);
  setText(value, text);
  setText(note, line);
}

function showFailure(line) {
  block(false);
  show(0, UPDATE.failed, line);
  if (seenRunning) showError(UPDATE.failedMessage);
  seenRunning = false;
  useFailure();
}

/** The state, the percentage and, only from ours, the reason of a failure. */
async function readProgress() {
  const answer = await request('/ota-progress', { signal: AbortSignal.timeout(ANSWER_LIMIT_MS) });
  latest = (await answer.text()).trim();
  const [state, percent, , code] = latest.split(':');
  return { state, percent: Math.min(100, Math.max(0, Number(percent) || 0)), code };
}

async function waitForReturn(since) {
  if (await isAnswering('/ota-state', ANSWER_LIMIT_MS)) {
    location.reload();
    return;
  }
  if (performance.now() - since > LONG_WAIT_MS) setText(note, FROM_FILE.stillWaiting);
  setTimeout(waitForReturn, NO_ANSWER_AGAIN_MS, since);
}

/** The thermostat restarts now; the page loads again when it answers. */
export function showRestart(line) {
  show(100, UPDATE.restarting, line);
  if (!FIXES.updateFromFile) {
    setTimeout(() => location.reload(), RELOAD_MS);
    return;
  }
  block(true);
  setTimeout(waitForReturn, RELOAD_MS, performance.now());
}

/** Something was running, and now the thermostat knows nothing of it: "done" was missed, for example by a locked phone, or the power was cut. */
async function findOutTheEnd(again) {
  try {
    if (await isReplaced()) location.reload();
    else showFailure(UPDATE.kept);
  } catch {
    again(NO_ANSWER_AGAIN_MS);
  }
}

/** Shows an installation for as long as it runs, whoever started it. Asked once when the page loads. */
export async function followInstallation() {
  round += 1;
  const mine = round;
  const again = ms => setTimeout(() => { if (mine === round) followInstallation(); }, ms);
  let answer;
  try {
    answer = await readProgress();
  } catch {
    again(NO_ANSWER_AGAIN_MS);
    return;
  }
  if (mine !== round) return; // also an answer from before the thermostat had the file, heard only after the one to the upload
  const { state, percent, code } = answer;
  if (state === 'run') {
    seenRunning = true;
    if (FIXES.updateFromFile) block(true);
    const mayLeave = FIXES.updateFromFile && percent >= RECEIVED_PERCENT;
    show(percent, percent ? UPDATE.percent(percent) : UPDATE.starting, mayLeave ? `${UPDATE.keepPowered} ${FROM_FILE.mayLeave}` : UPDATE.keepPowered);
    again(AGAIN_MS);
  } else if (isSending) { // the thermostat has not begun, or refuses the file; then the answer to the upload says why
    again(AGAIN_MS);
  } else if (state === 'done') {
    showRestart(UPDATE.done);
  } else if (state === 'fail') {
    showFailure(code === 'flash' ? REFUSED.flash : UPDATE.kept);
  } else if (FIXES.updateFromFile && seenRunning) {
    await findOutTheEnd(again);
  } else {
    block(false);
    installing.hidden = true;
  }
}

/** After the refusal "Another update is running": shows it, if it is one with a progress. */
export async function followOther() {
  const { state } = await readProgress().catch(() => ({}));
  if (state === 'run') followInstallation();
}

const pause = ms => new Promise(done => setTimeout(done, ms));

/**
 * After a broken connection only the thermostat knows whether it has the whole file. Asks until that is clear; throws UploadLost if it has not.
 * older: the answer from before the upload; if it is still the same failure, nothing has arrived.
 */
async function askWhetherItGoesOn(older) {
  round += 1; // the questions of followInstallation() end here
  setText(note, FROM_FILE.asking);
  for (;;) {
    try {
      const { state, percent, code } = await readProgress();
      if (state === 'fail' && latest === older) throw new UploadLost();
      if (state === 'done' || code === 'flash' || (state === 'run' && percent >= RECEIVED_PERCENT)) return;
      if (state === 'fail') throw new UploadLost(code);
      if (state !== 'run') { // while it still receives, it has not noticed yet
        if (!await isReplaced()) throw new UploadLost();
        location.reload();
        return;
      }
    } catch (error) {
      if (error instanceof UploadLost) throw error;
    }
    await pause(NO_ANSWER_AGAIN_MS);
  }
}

/** Shows the card while send() brings a file to the thermostat, and what comes after it. A refusal is thrown on, as HttpError or UploadLost. */
export async function followSending(send) {
  const older = latest;
  isSending = true;
  block(true);
  show(0, UPDATE.starting, UPDATE.keepPowered);
  followInstallation();
  try {
    await send().catch(error => {
      if (error instanceof HttpError) throw error;
      return askWhetherItGoesOn(older);
    });
  } catch (error) {
    readProgress().catch(() => {}); // remembers this failure as the latest
    isSending = false;
    round += 1; // nothing to follow any more
    installing.hidden = true;
    block(false);
    throw error;
  }
  isSending = false;
  seenRunning = true; // the file was accepted, so a failure is news even if it is the first thing heard
  followInstallation();
}
