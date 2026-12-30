// Backup, restart and reset on the page System (spec 03e, 6.7).
import { isStorageClosed, withTrialWarning } from './before-restart.js';
import { button, card, linkRow, row } from './blocks.js';
import { ask, oneAtATime, openDialog } from './dialog.js';
import { el } from './dom.js';
import { FIXES } from './fixes.js';
import { showError, showSuccess } from './messages.js';
import { isAnswering, refusalOf, request, sendJson } from './net.js';
import { SYSTEM } from './texts.js';

const LARGEST_BYTES = 65536;
const FIRST_QUESTION_MS = 6000;
const QUESTION_PERIOD_MS = 2000;
const ANSWER_LIMIT_MS = 2500;
const MOST_QUESTIONS = 40;
const RELOAD_MS = 1500; // long enough to read the message

/** The page still shows the old settings, the original leaves it so (B97). */
function loadAgain(waitMs = RELOAD_MS) {
  if (FIXES.reloadAfterReset) setTimeout(() => location.reload(), waitMs);
}

/** What our thermostat says after its "OK": skipped values, and whether the page is unprotected now (decision 53). The original says only "OK". */
const remarksIn = answer => answer.replace(/^OK\b[.\s]*/, '').trim();

async function restore(input) {
  const [file] = input.files;
  if (FIXES.chooseSameBackupAgain) input.value = ''; // or choosing the same file again would be no change for the browser: nothing happens
  if (!file) return;
  if (file.size > LARGEST_BYTES) {
    showError(SYSTEM.fileTooLarge);
    return;
  }
  if (!await ask({ title: SYSTEM.restoreTitle, text: SYSTEM.restoreText(file.name), action: SYSTEM.restoreAction })) return;
  let remarks;
  try {
    const text = await file.text();
    JSON.parse(text); // only a check: the file is sent as it is
    const response = await request('/upload-config', { method: 'POST', body: text });
    remarks = remarksIn(await response.text());
  } catch (error) {
    showError(SYSTEM.restoreFailed((await refusalOf(error)).text ?? error.message));
    return;
  } finally {
    input.value = '';
  }
  if (remarks) {
    // Stays until it is closed: a message would be gone with the loading.
    await openDialog({ title: SYSTEM.restored, content: el('p', { class: 'dialog-text', text: remarks }), buttons: close => button(SYSTEM.understood, { kind: 'main', onclick: () => close() }) });
    loadAgain(0);
    return;
  }
  showSuccess(SYSTEM.restored);
  loadAgain();
}

/** Asks until the thermostat answers again, whatever it says, then loads the page. */
function followRestart(questionsLeft = MOST_QUESTIONS, waitMs = FIRST_QUESTION_MS) {
  if (questionsLeft === 0) return;
  setTimeout(async () => {
    if (await isAnswering('/system-status', ANSWER_LIMIT_MS)) location.reload();
    else followRestart(questionsLeft - 1, QUESTION_PERIOD_MS);
  }, waitMs);
}

/** A question, then an order to the thermostat. readText: a function, because the text depends on the state of the thermostat. */
function order({ title, readText, action }, address, done) {
  return oneAtATime(async () => {
    if (!await ask({ title, text: await readText(), action })) return;
    try {
      await sendJson(address, {});
    } catch (error) {
      const reason = (await refusalOf(error)).text;
      showError(reason ? SYSTEM.orderRefused(reason) : SYSTEM.orderFailed);
      return;
    }
    done();
  });
}

export function maintenanceCard() {
  const file = el('input', { type: 'file', accept: '.json,application/json', hidden: true, onchange: () => restore(file) });
  const showRestart = () => {
    showSuccess(SYSTEM.restarting);
    followRestart();
  };
  const restart = order({ title: SYSTEM.restartTitle, readText: () => withTrialWarning(SYSTEM.restartText), action: SYSTEM.restart }, '/restart', showRestart);
  let erasesAll = false;
  async function readResetText() {
    erasesAll = await isStorageClosed();
    return erasesAll ? withTrialWarning(SYSTEM.resetClosedText) : SYSTEM.resetText; // the usual reset does not restart
  }
  const reset = order({ title: SYSTEM.resetTitle, readText: readResetText, action: SYSTEM.resetAction }, '/reset-config', () => {
    if (erasesAll) {
      showRestart();
      return;
    }
    showSuccess(SYSTEM.resetDone);
    loadAgain();
  });
  return card(
    linkRow({ label: SYSTEM.update, hint: SYSTEM.updateHint, href: '/fwupdate' }),
    row({ label: SYSTEM.backup, hint: SYSTEM.backupHint, look: 'wrapped' },
      el('a', { class: 'button second small', href: '/download-config', download: SYSTEM.backupFile, text: SYSTEM.download }),
      button(SYSTEM.restore, { small: true, onclick: () => file.click() }), file),
    row({ label: SYSTEM.restart }, button(SYSTEM.restartButton, { small: true, onclick: restart })),
    linkRow({ label: SYSTEM.wifi, hint: SYSTEM.wifiHint, href: '/connect' }),
    row({ label: SYSTEM.reset, hint: SYSTEM.resetHint, look: 'danger' }, button(SYSTEM.resetButton, { kind: 'danger', small: true, onclick: reset })));
}
