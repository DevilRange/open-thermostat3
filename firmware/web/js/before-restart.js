// What the questions before a restart have to say in special states of the thermostat.
import { FIXES } from './fixes.js';
import { readJson } from './net.js';
import { SYSTEM } from './texts.js';

const ANSWER_LIMIT_MS = 2500;

/** The text of the question, with a warning if the restart removes the version on trial: only while it has not passed all checks (docs/features/F08-update-from-file.md, 5.6). */
export async function withTrialWarning(text) {
  const state = FIXES.updateFromFile && await readJson('/ota-state', ANSWER_LIMIT_MS).catch(() => null);
  return state?.trial && !state.passed ? `${text} ${SYSTEM.restartEndsTrial}` : text;
}

/** Without readable storage every reset, also that of the Wi-Fi, erases all that is stored and restarts (B144). */
export async function isStorageClosed() {
  if (!FIXES.tellClosedStorage) return false;
  const status = await readJson('/system-status', ANSWER_LIMIT_MS).catch(() => null);
  return status?.nvsStatus === 'FAILED';
}
