// The PID of a thermostat that nobody has heated with yet, and after a reset (docs/design-decisions.md, 89). No access to the page: tested in tests/web.

/** The same as kStart... in core/include/ot3/settings.h. */
export const START_PID = { pidKp: 20, pidKi: 0.005, pidFloor: 25 };

export const LOWEST_FLOOR = 10;
const ROOM_FOR_PID = 5;
const STEP = 0.5;

/** The highest PID floor that CH max leaves room for (docs/features/F10-pid-floor.md, rule 1). CH max counts from above 10, as in the firmware; 0 = no limit. */
export const highestFloor = chMax => (chMax > LOWEST_FLOOR ? chMax - ROOM_FOR_PID : Infinity);

/** The start value of the floor as far as CH max leaves room for it: 25, less, or none. */
export function startFloor(chMax) {
  const floor = Math.min(START_PID.pidFloor, Math.floor(highestFloor(chMax) / STEP) * STEP);
  return floor < LOWEST_FLOOR ? 0 : floor;
}

/**
 * Lowers a floor that the person has never set while CH max leaves no room for it, and takes that back when there is room again. Returns a function for each change of the
 * form: true while the floor is lowered. Stored as 25 counts as never set; whoever has chosen 25 loses nothing by it, because more is not possible.
 */
export function startFloorFollower(form, isPid) {
  let lowered = null;
  return () => {
    const now = Number.parseFloat(form.value('pidFloor'));
    const isUntouched = Number.parseFloat(form.loadedValue('pidFloor')) === START_PID.pidFloor && (now === START_PID.pidFloor || now === lowered);
    if (!isUntouched) return false;
    const matters = isPid(form) && (form.isChanged('chMax') || form.isChanged('heatingAlgorithm'));
    const wanted = matters ? startFloor(form.number('chMax')) : START_PID.pidFloor;
    lowered = wanted === START_PID.pidFloor ? null : wanted;
    if (wanted !== now) form.set({ pidFloor: wanted });
    return lowered !== null;
  };
}
