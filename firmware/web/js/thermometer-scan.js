// Search for Bluetooth thermometers with the list of those found (spec 03e, 6.5).
import { button, progressBar } from './blocks.js';
import { el, setText } from './dom.js';
import { n1, whole } from './formats.js';
import { showError } from './messages.js';
import { readJson, sendJson } from './net.js';
import { SENSOR } from './texts.js';

const PERIOD_MS = 1000;
const ANSWER_LIMIT_MS = 4000;
const LONGEST_MS = 36000;
const BAR_FULL_MS = 31000;

const wait = ms => new Promise(resolve => { setTimeout(resolve, ms); });
const readResults = () => readJson('/last-scan-results', ANSWER_LIMIT_MS);

/**
 * onPick(address) is called for a click on a thermometer. Returns { startRow, list, unpick }; unpick(address) takes the mark
 * "Selected" from the line that was clicked, if it is not the one of this address.
 */
export function buildScan(onPick) {
  const start = button(SENSOR.scan, { small: true, onclick: scan });
  const bar = progressBar();
  const status = el('div', { class: 'scan-status' });
  const progress = [bar.element, status];
  const list = el('div');
  const lines = new Map(); // by address; a line stays as it came until the next scan

  function mark(address) {
    for (const [other, line] of lines) line.lastElementChild.hidden = other !== address;
  }

  function unpick(address) {
    for (const [other, line] of lines) if (other !== address) line.lastElementChild.hidden = true;
  }

  function addLine(device) {
    const address = device.Address;
    const line = el('button', { class: 'row found', type: 'button', onclick: () => { mark(address); onPick(address); } },
      el('span', { class: 'row-label' },
        el('span', { class: 'found-address', text: address }),
        el('span', { class: 'row-hint', text: SENSOR.device(n1(device.Temperature), whole(device.Humid), whole(device.BatteryLevel), whole(device.Rssi)) })),
      el('span', { class: 'found-picked', hidden: true, text: SENSOR.picked }));
    lines.set(address, line);
    list.append(line); // the others stay where they are, under the finger and with the focus
  }

  function showProgress(shown) {
    for (const part of progress) part.hidden = !shown;
  }

  /** Asks until the thermostat has finished and adds each thermometer when it is first named. Returns whether the last question had an answer. */
  async function follow() {
    const started = performance.now();
    let answer;
    do {
      await wait(PERIOD_MS);
      bar.set(Math.min(100, ((performance.now() - started) / BAR_FULL_MS) * 100));
      answer = await readResults().catch(() => null);
      for (const device of answer?.devices ?? []) if (!lines.has(device.Address)) addLine(device);
      if (lines.size) setText(status, SENSOR.found(lines.size));
    } while ((!answer || answer.scanning) && performance.now() - started < LONGEST_MS);
    return Boolean(answer);
  }

  /** Another page may have started a scan; then this one joins it. */
  async function isRunning() {
    try {
      return (await readResults()).scanning;
    } catch {
      return false;
    }
  }

  function end(text) {
    showProgress(false);
    setText(start, text);
    start.disabled = false;
  }

  async function scan() {
    start.disabled = true;
    setText(start, SENSOR.scanning);
    lines.clear();
    list.replaceChildren();
    bar.set(0);
    setText(status, SENSOR.listening);
    showProgress(true);
    try {
      await sendJson('/start-scan', {});
    } catch {
      if (!await isRunning()) {
        showError(SENSOR.scanRefused);
        end(SENSOR.scan);
        return;
      }
    }
    const inContact = await follow();
    if (!lines.size) list.append(el('div', { class: 'row found-nothing', text: inContact ? SENSOR.nothingFound : SENSOR.contactLost }));
    end(lines.size ? SENSOR.scanAgain : SENSOR.scan);
  }

  showProgress(false);
  return { startRow: el('div', { class: 'row' }, start, progress), list, unpick };
}
