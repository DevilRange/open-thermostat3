// The built-in sensor stands in for a room sensor that has failed (F01), and the thermostat goes without some parts after repeated crashes (decision 68):
// the notices of Home, Room sensor and System about both, and about a thermometer that repeats itself.
import { banner } from './blocks.js';
import { setText } from './dom.js';
import { FIXES } from './fixes.js';
import { duration } from './formats.js';
import { FALLBACK } from './texts.js';

const SECONDS_PER_MINUTE = 60;
const MINUTES_PER_HOUR = 60;
const HOURS_FROM_MIN = 90;
const LEFT_OUT = ['Bluetooth', 'MQTT']; // room sensors that a reduced start goes without

/** Only read from /system-status: what a message of the WebSocket leaves out would stay on the page. */
export const isFallingBack = status => Number.isFinite(status?.roomFallbackMin);

const isReduced = status => FIXES.tellReducedStart && status.reducedStart === true && Number.isFinite(status.reducedMin);
/** The thermostat has left the sensor out itself, so it has not failed. */
const isLeftOut = status => isReduced(status) && isFallingBack(status) && LEFT_OUT.includes(status.sensorType);

export function fallbackText(status) {
  if (!isFallingBack(status) || isLeftOut(status)) return '';
  const minutes = status.roomFallbackMin;
  return minutes ? FALLBACK.since(duration(minutes * SECONDS_PER_MINUTE)) : FALLBACK.now;
}

/** For how long at most the thermostat still goes without some parts; '' in a normal start. */
export function reducedTime(status) {
  if (!isReduced(status)) return '';
  const minutes = status.reducedMin;
  return minutes < HOURS_FROM_MIN ? `${minutes} min` : `${Math.ceil(minutes / MINUTES_PER_HOUR)} h`;
}

export function reducedText(status) {
  if (!isReduced(status)) return '';
  const text = FALLBACK.reduced(reducedTime(status));
  return isLeftOut(status) ? `${text} ${FALLBACK.measures}` : text;
}

/** A thermometer that has only repeated itself for half an hour (F12). */
export const repeatsText = status => (FIXES.tellRepeatingThermometer && status.thermometerRepeats === true ? FALLBACK.repeats : '');

/** element: hidden while there is nothing to say. show(status) brings it up to date. textOf: one of those above. */
export function statusNotice(textOf) {
  const element = banner('warning', '');
  element.hidden = true;
  function show(status) {
    const text = textOf(status);
    element.hidden = !text;
    if (text) setText(element.querySelector('.banner-text'), text);
  }
  return { element, show };
}
