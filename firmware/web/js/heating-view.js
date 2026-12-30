// What the Heating page says about the water and the outside temperature (spec 03e, 6.4). No access to the page: tested in tests/web.
import { FIXES } from './fixes.js';
import { n1 } from './formats.js';
import { AUTO, VENDORS_SOURCE, isBoilerSensor } from './outside-view.js';
import { HEATING } from './texts.js';

const NO_DEMAND_C = 10.5; // a water setpoint up to here means: no heating
const DESIGN_OUTSIDE_C = -10;
const DESIGN_FLOW_C = { min: 28, max: 85 };

/** The names of each outside source in /config-thermostat-state. 1 and 6 are both the boiler's sensor, which has no "connected". */
const SOURCES = { 0: 'onewire', 2: 'mqttOut', 4: 'weatherapi', 5: 'openWeatherMap' };

/** "Flow demand now": [value, hint]. */
export function demandTexts({ chTarget, chTemp }) {
  const wanted = chTarget > NO_DEMAND_C;
  return [wanted ? `${n1(chTarget)} °C` : HEATING.noDemand, HEATING.waterNow(n1(chTemp), wanted ? HEATING.heating : HEATING.satisfied)];
}

/**
 * The outside temperature of a source, or null; a last value of a source that has gone silent does not count. The original takes one it does not know, as 3, for the first.
 * stored: the source in use. What the boiler sends is not always a value, for example 0.0 of a boiler without a sensor (B11): outsideTemp is what the control makes of it.
 */
export function outsideOf(source, live, stored) {
  if (isBoilerSensor(source)) return live?.[FIXES.showOutsideInUse && isBoilerSensor(stored) ? 'outsideTemp' : 'outsideOtTemp'] ?? null;
  if (source === VENDORS_SOURCE && FIXES.tellOutsideInUse) return live?.outsideTemp ?? null;
  const name = SOURCES[source] ?? (FIXES.tellOutsideInUse ? '' : SOURCES[0]);
  return live?.[`${name}Connected`] ? live[`${name}Temp`] ?? null : null;
}

export function sourceHint(source) {
  const known = HEATING.sources.find(([value]) => value === source);
  if (known) return known[2];
  if (!FIXES.tellOutsideInUse) return HEATING.sources[0][2];
  return source === VENDORS_SOURCE ? sourceHint(AUTO) : HEATING.unknownSource;
}

export function sourceValue(source, live, stored) {
  const value = outsideOf(source, live, stored);
  return value === null ? HEATING.noData : `${n1(value)}°C`;
}

/** The design flow of Hybrid that belongs to a heating curve. */
export function designFlow(offset, slope) {
  return Math.round(Math.min(Math.max(offset + slope * DESIGN_OUTSIDE_C, DESIGN_FLOW_C.min), DESIGN_FLOW_C.max));
}

const LOWEST_FLOOR = 10;
const HIGHEST_FLOOR = 60;
const ROOM_FOR_PID = 5;

/** Why this PID floor is not possible, or null (docs/features/F10-pid-floor.md, rule 1). CH max counts from above 10, as in the firmware; 0 = no limit. */
export function floorFault(floor, chMax) {
  if (floor === 0) return null;
  if (floor < LOWEST_FLOOR) return HEATING.floorTooLow(LOWEST_FLOOR);
  const highest = chMax > LOWEST_FLOOR ? chMax - ROOM_FOR_PID : Infinity;
  if (highest < LOWEST_FLOOR) return HEATING.noRoomForFloor(chMax);
  if (floor > highest) return HEATING.floorTooHigh(highest, chMax);
  return floor > HIGHEST_FLOOR ? HEATING.floorAboveRange(HIGHEST_FLOOR) : null;
}

/** What to say about the floor in use, or null while it is the stored one: CH max or the limit of the boiler can be lower than when it was saved (F10, rule 1). */
export function floorInUse(stored, inUse) {
  if (!FIXES.tellFloorInUse || !Number.isFinite(inUse) || stored <= LOWEST_FLOOR || inUse === stored) return null;
  return inUse > 0 ? HEATING.floorInUse(n1(inUse)) : HEATING.floorNotInUse;
}

/** Whether the stored CH min may have been meant as the PID floor (F11, A5). Below 10 it does nothing. */
export const asksForFloor = (floor, chMin) => floor === 0 && chMin >= LOWEST_FLOOR;
