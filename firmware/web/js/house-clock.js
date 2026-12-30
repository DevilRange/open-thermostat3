// The time in the house, also for somebody who is in another time zone (B95). No access to the page: tested in tests/web.
import { FIXES } from './fixes.js';

const DATE_AND_TIME = /^(\d{4}-\d\d-\d\d)[ T](\d\d:\d\d:\d\d)$/;
const ZONES_DIFFER_BY_S = 900;

/** All times are Dates whose UTC parts (getUTCHours and so on) are what a clock on the wall shows. */
export class HouseClock {
  #aheadS = null; // the clock of the thermostat minus that of this device, zone included; null = not known

  /** text: `time` of /system-status. Without a date (3.0.0) the clock and zone of this device count, as in the original. */
  read(text, nowMs = Date.now()) {
    const [, date, time] = DATE_AND_TIME.exec(text) ?? [];
    this.#aheadS = date && FIXES.useThermostatClock ? (Date.parse(`${date}T${time}Z`) - nowMs) / 1000 : null;
  }

  /** Now, by the clock of the thermostat. */
  now(nowMs = Date.now()) {
    return this.#aheadS === null ? this.at(nowMs / 1000) : new Date(nowMs + this.#aheadS * 1000);
  }

  /** The moment unixS. Only the zone counts here: a clock that is some minutes wrong must not move it. */
  at(unixS) {
    const zoneS = this.#aheadS === null ? -60 * new Date(unixS * 1000).getTimezoneOffset() : Math.round(this.#aheadS / ZONES_DIFFER_BY_S) * ZONES_DIFFER_BY_S;
    return new Date((unixS + zoneS) * 1000);
  }
}
