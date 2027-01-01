// Faults of the original page that this page corrects (docs/original-bugs.md), one switch each. With all switches off the
// page behaves exactly like the original; only that state is compared with it. The simulated thermostat serves this file in
// both states, so each switch stays on a line of its own. "open": no place asks for it yet.
// No faults but additions (docs/features/): F01, F02, F04, F05, F06, F07, F08, F10, F11, F12, F15. D: number of a decision (docs/design-decisions.md).
// No switch for B98 (wrong defaults in the help): the help texts are our own and name the real ones.
export const FIXES = {
  refuseLockWithoutPassword: true, // own check
  lockDialWhileOffline: true, // B91
  checkNumbersBeforeSending: true, // B92
  showErrorsAsTheyAre: true, // B93
  showUnknownAsDash: true, // B94
  useThermostatClock: true, // B95
  discardResetsThermometer: true, // B96
  reloadAfterReset: true, // B97
  currentTimeZones: true, // B99
  onePollLoop: true, // B100
  sortTimesAfterEditing: true, // B101
  dayNamesReact: true, // B102
  breakLongTopics: true, // B103
  keepCurveAtLimits: true, // B104
  paleTilesWithoutBoiler: true, // B105
  refuseLongPassword: true, // B111
  tellUploadCanBeRepeated: true, // B112
  targetOfEachMode: true, // B126
  dragKeepsItsValue: true, // B127
  scheduleStaysOpen: true, // B128
  noticeSilence: true, // B129
  tellLoginFaults: true, // B130
  clicksPassMessages: true, // B135
  keepChangesWhileSaving: true, // B136
  warnAsTheControlSees: true, // B137
  keysOpenTabs: true, // B138
  tellClosedStorage: true, // B144
  chooseSameBackupAgain: true, // B156
  waterRangeOfBoiler: true, // B146
  tellTimeLeftWithoutClock: true, // B37
  tellOutsideInUse: true, // D65
  showOutsideInUse: true, // B11
  nameThePointOfTheControl: true, // B176
  tellOpenKeys: true, // D64
  roomForNumbers: true, // B160
  wrapNarrowPoints: true, // B169
  drawSnowflakeLines: true, // B106
  sensorFallback: true, // F01
  convertExhaust: true, // F02
  tellRepeatingThermometer: true, // F12
  showBuiltInSensor: true, // F04
  tellReducedStart: true, // D68
  sendOwnScheduleChanges: true, // B188
  configurableBoost: true, // F07
  switchOpenWindowDetection: true, // F06
  updateFromFile: true, // F08
  ownPidFloor: true, // F10
  burnerProtection: true, // F05
  tellFloorInUse: true, // F10
  tellClosedExtras: true, // F11
  tellNotSaved: true, // F11
  sensorPageFollowsSource: true, // D85
  tellTargetLimits: true, // D86
  tellOtherExhaustFormat: true, // D87
  showChip: true, // F15
  showChipRestarts: true, // F13
  startValuesOfPid: true, // D89
};
