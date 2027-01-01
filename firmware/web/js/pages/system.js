// System (spec 03e, 6.7): how the thermostat is doing, access, looks, screen, backup, restart and reset.
import { button, row, sectionTitle, statusRow } from '../blocks.js';
import { segments, switchControl } from '../controls.js';
import { el } from '../dom.js';
import { FIXES } from '../fixes.js';
import { maintenanceCard } from '../maintenance.js';
import { readJson, readRepeatedly, sendJson } from '../net.js';
import { reducedText, statusNotice } from '../sensor-fallback.js';
import { buildSettingsPage } from '../settings-page.js';
import { STATUS_ROWS, isBluetooth, needsExhaustSwitch, showsBuiltIn, showsChip, showsChipRestarts } from '../system-status.js';
import { SYSTEM } from '../texts.js';

const READ_AGAIN_MS = 2000;
const LONGEST_PASSWORD_BYTES = 241;
const BLUETOOTH_ROWS = ['bleSignal', 'bleBattery', 'bleLoss'];
const BYTE = { kind: 'number', min: 0, max: 255, whole: true };

const isProtected = form => form.value('webAuthEn');

/** Bytes that the password takes in the request, where " and \ need two. */
const bytesOf = password => new TextEncoder().encode(password.replace(/["\\]/g, '$&$&')).length;

function passwordProblem(password, form) {
  if (FIXES.refuseLongPassword && bytesOf(password) > LONGEST_PASSWORD_BYTES) return SYSTEM.passwordTooLong(LONGEST_PASSWORD_BYTES);
  const missing = isProtected(form) && form.isChanged('webAuthEn') && !password && !form.hasStoredPassword('webAuthPass');
  return FIXES.refuseLockWithoutPassword && missing ? SYSTEM.passwordMissing : null;
}

async function signOut() {
  await sendJson('/logout', {}).catch(() => {}); // the login page shows whether it worked
  location.assign('/login');
}

/** The status cards. show(status) brings them up to date. */
function buildStatus() {
  const shown = [];
  const reduced = statusNotice(reducedText);
  function group(name) {
    const lines = Object.entries(STATUS_ROWS[name]).map(([key, read]) => ({ key, read, line: statusRow(SYSTEM.rows[key]) }));
    shown.push(...lines);
    return lines.map(({ line }) => line.element);
  }
  function show(status) {
    reduced.show(status);
    for (const { key, read, line } of shown) {
      line.set(...read(status));
      if (BLUETOOTH_ROWS.includes(key)) line.element.hidden = !isBluetooth(status);
      if (key === 'restart') line.element.hidden = !status.restartReason;
      if (key === 'exhaust') line.element.hidden = !needsExhaustSwitch(status);
      if (key === 'builtIn') line.element.hidden = !showsBuiltIn(status);
      if (key === 'chip') line.element.hidden = !showsChip(status);
      if (key === 'chipRestarts') line.element.hidden = !showsChipRestarts(status);
    }
  }
  return { group, show, notice: reduced.element };
}

/** Reads the status again and again while the switch is on; switching off reads it a last time. */
function buildLiveRow(show) {
  let end;
  const toggle = switchControl({ label: SYSTEM.live, onInput: follow });
  function follow(live) {
    toggle.show(live);
    end?.();
    if (live) end = readRepeatedly('/system-status', READ_AGAIN_MS, show);
    else readJson('/system-status').then(show, () => {});
  }
  follow(true);
  return row({ label: SYSTEM.live, hint: SYSTEM.liveHint }, toggle.element);
}

const status = buildStatus();
const statusList = name => () => el('div', { class: 'status-list', role: 'list' }, status.group(name));

buildSettingsPage({
  page: 'system',
  loads: ['/config-state', '/system-data'],
  sections: [
    { title: SYSTEM.status, rows: [() => buildLiveRow(status.show), statusList('device')] },
    { title: SYSTEM.sensor, rows: [statusList('sensor')] },
    { title: SYSTEM.openTherm, rows: [statusList('boiler')], more: [{ name: 'memberId', ...BYTE, address: '/save-member-id' }] },
    {
      title: SYSTEM.lock,
      note: SYSTEM.lockNote,
      rows: [
        { name: 'webAuthEn', kind: 'switch' },
        { name: 'webAuthPass', readAs: 'webAuthHasPass', kind: 'password', check: passwordProblem, when: isProtected },
        { build: () => el('div', { class: 'row' }, button(SYSTEM.signOut, { small: true, onclick: signOut })), when: isProtected },
      ],
    },
    { title: SYSTEM.appearance, rows: [themeRow] },
    {
      title: SYSTEM.display,
      rows: [
        { name: 'dispActBrightness', ...BYTE },
        { name: 'dispDimBrightness', ...BYTE },
        { name: 'dispDimTimeout', ...BYTE, unit: 's' },
        { name: 'dispOffTimeout', ...BYTE, unit: 's' },
      ],
    },
  ],
}).then(page => {
  if (!page) return;
  page.main.prepend(status.notice);
  status.show(page.values);
  page.main.querySelector('.save-bar').before(sectionTitle(SYSTEM.maintenance), maintenanceCard());
});

function themeRow() {
  const choice = segments({ label: SYSTEM.theme, options: SYSTEM.themes, onInput: value => {
    ot3Theme.choose(value);
    choice.show(value);
  } });
  choice.show(ot3Theme.chosen());
  return row({ label: SYSTEM.theme }, choice.element);
}
