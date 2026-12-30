// Connectivity (spec 03e, 6.6). A good example of a settings page.
import { isStorageClosed, withTrialWarning } from '../before-restart.js';
import { button, card, row, rowValue, sectionTitle } from '../blocks.js';
import { ask, oneAtATime } from '../dialog.js';
import { el, marked, setText } from '../dom.js';
import { FIXES } from '../fixes.js';
import { NO_NUMBER } from '../formats.js';
import { showError } from '../messages.js';
import { readJson, refusalOf, sendJson } from '../net.js';
import { buildSettingsPage } from '../settings-page.js';
import { CONNECT } from '../texts.js';

const WIFI_LIMIT_MS = 4000;
const LONGEST_TIMEOUT_MS = FIXES.checkNumbersBeforeSending ? 2147483647 : undefined; // more is ignored; the original says nothing (B92)
const FIRST_QUESTION_MS = 8000;
const QUESTION_PERIOD_MS = 3000;
const QUESTIONS_END_MS = 75000;
const RESET_FAILED_SHOWN_MS = 8000;
const SIGNAL_LIMITS_DBM = [[-60, 'strong'], [-70, 'good'], [-80, 'weak']];

let hotspot = CONNECT.someHotspot;
const network = rowValue(CONNECT.loading);
const address = rowValue(CONNECT.loading);
const networkRow = row({ label: CONNECT.network, hint: ' ' }, network);

const openForgetRow = () => row({ label: CONNECT.forget, hint: CONNECT.forgetHint, look: 'danger wrapped' },
  button(CONNECT.forgetButton, { kind: 'danger', small: true, onclick: oneAtATime(forget) }));

const page = buildSettingsPage({
  page: 'connect',
  loads: ['/config-state'],
  alsoStored: ['wifi'],
  sections: [
    {
      title: CONNECT.wifi,
      rows: [() => networkRow, () => row({ label: CONNECT.address, look: 'wrapped' }, address)],
      more: [openForgetRow],
      moreTitle: CONNECT.trouble,
    },
    {
      title: CONNECT.broker,
      note: CONNECT.brokerNote,
      rows: [
        { name: 'mqttAddress', kind: 'text' },
        { name: 'mqttPort', kind: 'number', min: 1, max: 65535, step: 1, whole: true, width: 'wide' },
        { name: 'mqttUser', kind: 'text' },
        { name: 'mqttPassword', kind: 'password', readAs: 'mqttHasPassword' },
      ],
      more: [
        { name: 'mqttUseTls', kind: 'switch' },
        { name: 'mqttConnectionTimeout', kind: 'number', min: 0, max: LONGEST_TIMEOUT_MS, step: 1, whole: true, width: FIXES.roomForNumbers ? 'widest' : 'wide', unit: 'ms' },
        { name: 'mqttHaStatePeriod', kind: 'number', min: 1, max: 255, step: 1, whole: true, unit: 's' },
        { name: 'mqttUseUniqueTopics', kind: 'switch' },
        ...(FIXES.convertExhaust ? [{ name: 'exhaustOther', isExtra: true, kind: 'switch' }] : []),
        { name: 'otMqttPub', kind: 'choice', options: [...CONNECT.frameFormats.entries()] },
      ],
    },
    { title: CONNECT.time, more: ['sntpServer1', 'sntpServer2', 'sntpServer3'].map(name => ({ name, kind: 'text' })) },
    { title: CONNECT.debug, rows: [{ name: 'otSerialOut', kind: 'switch' }] },
  ],
});

readWifi();

async function readWifi() {
  const hint = networkRow.querySelector('.row-hint');
  hint.hidden = true;
  let wifi;
  try {
    wifi = await readJson('/wifi-state', WIFI_LIMIT_MS);
  } catch {
    setText(network, CONNECT.notConfigured);
    setText(address, NO_NUMBER);
    return;
  }
  hotspot = wifi.apSsid || CONNECT.someHotspot;
  setText(network, wifi.ssid || CONNECT.notConfigured);
  hint.hidden = !wifi.rssi;
  setText(hint, CONNECT.signal(wifi.rssi, strengthOf(wifi.rssi)));
  setText(address, [wifi.ip, wifi.host && CONNECT.localName(wifi.host)].filter(Boolean).join(CONNECT.addressGap) || NO_NUMBER);
}

function strengthOf(rssi) {
  const found = SIGNAL_LIMITS_DBM.find(([from]) => rssi >= from);
  return CONNECT.strengths[found ? found[1] : 'veryWeak'];
}

async function forget() {
  const text = await isStorageClosed() ? CONNECT.forgetClosedText(hotspot) : CONNECT.forgetText(hotspot);
  if (!await ask({ title: CONNECT.forgetTitle, text: await withTrialWarning(text), action: CONNECT.forgetAction })) return;
  try {
    await sendJson('/reset-wifi', {});
  } catch (error) {
    showError(CONNECT.forgetFailed((await refusalOf(error)).text ?? error.message));
    return;
  }
  const status = rowValue(CONNECT.restarting);
  const { main } = await page;
  main.replaceChildren(
    sectionTitle(CONNECT.resetTitle),
    card(
      row({ label: CONNECT.restarting, look: 'stacked' }, el('div', { class: 'steps' }, CONNECT.steps(hotspot).map(parts => el('div', {}, marked(parts))))),
      row({ label: CONNECT.status, look: 'wrapped' }, status)));
  followReset(status);
}

/** Asks for a while whether the old address still answers. If it does, the reset did not work. */
function followReset(status) {
  const end = performance.now() + QUESTIONS_END_MS;
  async function question() {
    try {
      await readJson('/wifi-state', QUESTION_PERIOD_MS);
    } catch {
      const over = performance.now() >= end;
      setText(status, over ? CONNECT.done(hotspot) : CONNECT.gone(hotspot));
      if (!over) setTimeout(question, QUESTION_PERIOD_MS);
      return;
    }
    setText(status, CONNECT.stillHere);
    showError(CONNECT.stillHereMessage, RESET_FAILED_SHOWN_MS);
  }
  setTimeout(question, FIRST_QUESTION_MS);
}
