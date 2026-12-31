// Which outside temperature the heating curve works with while its source has none (spec 03c, 3c-9). For Heating and Home.
// And which sources take the boiler's value. No access to the page: tested in tests/web.
import { n1 } from './formats.js';
import { OUTSIDE } from './texts.js';

export const VENDORS_SOURCE = 3; // the weather service of DIYLESS: not asked by this firmware, which then uses the boiler's value as with AUTO (decision 65)
export const AUTO = 6;

/** The sources that are the boiler's sensor. Only with these the heating stays off if no value has come since the start (decision 1). */
export const isBoilerSensor = source => source === 1 || source === AUTO;

/** The sentence about it, or null: there is a value, or the thermostat does not say it. Only right for the heating curve. */
export function outsideText({ curveOutsideState: state, curveOutsideTemp: value }, source) {
  if (state === 'none') return isBoilerSensor(source) ? OUTSIDE.none : OUTSIDE.waiting;
  const text = { last: OUTSIDE.last, assumed: OUTSIDE.assumed }[state]?.(n1(value));
  if (!text) return null;
  return isBoilerSensor(source) ? `${text} ${OUTSIDE.offAfterRestart}` : text;
}
