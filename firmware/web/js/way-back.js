// The question before the vendor's firmware is started again (docs/features/F11-moving-in-and-back.md, B2 and B3).
import { checkLine } from './controls.js';
import { ask } from './dialog.js';
import { el } from './dom.js';
import { n1 } from './formats.js';
import { readJson } from './net.js';
import { START_PID } from './pid-start.js';
import { FROM_FILE, WAY_BACK } from './texts-update.js';

const ANSWER_LIMIT_MS = 2500;
const PID = 0;
const HYBRID = 3;
const LOWEST_CH_MIN = 10; // below, it does nothing
const VENDORS_BOOST = { boostDelta: 2, boostMinutes: 60 };

/** What will be different there, only for settings that are in use. settings: the answer of /config-state, with Hybrid also that of /algo-state. */
export function lossesOf(settings) {
  const hasFloor = settings.heatingAlgorithm === PID && settings.pidFloor > 0;
  const hasOwnBoost = Object.entries(VENDORS_BOOST).some(([name, theirs]) => (settings[name] ?? theirs) !== theirs);
  return [
    hasFloor && WAY_BACK.floor(n1(settings.pidFloor)),
    settings.pidFloor > START_PID.pidFloor && hasFloor && !(settings.chMin >= LOWEST_CH_MIN) && WAY_BACK.setChMin, // no boiler needs as little as the start value
    settings.burnerProt > 0 && WAY_BACK.burnerProtection,
    settings.sensorFallback === true && WAY_BACK.sensorFallback,
    settings.exhaustOther === true && WAY_BACK.exhaustOther,
    hasOwnBoost && WAY_BACK.boost,
    settings.heatingAlgorithm === HYBRID && settings.openWindowEn === false && WAY_BACK.openWindow,
  ].filter(Boolean);
}

async function readSettings() {
  const read = address => readJson(address, ANSWER_LIMIT_MS).catch(() => ({})); // the question comes also without them
  const settings = await read('/config-state');
  return settings.heatingAlgorithm === HYBRID ? { ...settings, ...await read('/algo-state') } : settings;
}

/** Returns null, or { removeExtras } if the person agrees. */
export async function askBeforeVendors({ title, action }) {
  const losses = lossesOf(await readSettings());
  const remove = checkLine(WAY_BACK.remove, isChecked => (isChecked ? WAY_BACK.removed : WAY_BACK.kept));
  const agreed = await ask({
    title, action, text: `${FROM_FILE.vendorText} ${WAY_BACK.oldSettings} ${WAY_BACK.keepPowered}`,
    more: [losses.length > 0 && el('ul', { class: 'losses' }, losses.map(text => el('li', { text }))), remove.element],
  });
  return agreed ? { removeExtras: remove.isChecked() } : null;
}
