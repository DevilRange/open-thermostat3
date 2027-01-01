// Every text of the pages (spec 03e). Texts with values are functions. Field texts carry the name of the API field.
export const PRODUCT = 'Open Thermostat 3';
/** The version of the firmware, which stands in the address of this file: /a/3.0.0/js/texts.js. */
export const VERSION = new URL(import.meta.url).pathname.split('/')[2];

export const PAGE_TITLES = {
  home: 'Home', water: 'Hot water', schedule: 'Schedule', heating: 'Heating', sensor: 'Room sensor', connect: 'Connectivity',
  system: 'System', update: 'Firmware update', hybrid: 'Hybrid algorithm', login: 'Sign in',
};

export const FRAME = {
  homeHead: 'Thermostat', back: 'Back', menu: 'Menu', close: 'Close', cancel: 'Cancel', dismiss: 'Dismiss',
  online: 'Online', offline: 'Offline', connecting: 'Connecting',
  foot: `${PRODUCT} · fw ${VERSION} · served locally`,
};

export const DIAL = {
  waiting: 'Thermostat', waitingStatus: 'Connecting…', noValue: '—', offline: 'Offline',
  idle: 'Idle', heating: 'Heating', cooling: 'Cooling', heatingWater: 'Heating water', manual: 'Manual', heatingManual: 'Heating · manual',
  now: value => `Now ${value}°`, flow: value => `Flow ${value}°`, flowSetpoint: 'Flow setpoint',
  lower: 'Lower target', raise: 'Raise target',
  spoken: target => `Target ${target} degrees`, spokenManual: target => `Boiler flow ${target} degrees`,
  spokenHeating: 'heating', spokenWaiting: 'No data, connecting', spokenLocked: 'Locked, offline', spokenUnknown: 'Target not known yet',
  modeGroup: 'Operating mode',
  modes: {
    heat: { label: 'Heating', button: 'Auto (room temp)', slider: 'Heating temperature' },
    cool: { label: 'Cooling', button: 'Cool (room temp)', slider: 'Heating temperature' },
    manual: { label: 'Boiler', button: 'Manual (boiler temp)', slider: 'Boiler flow temperature' },
    off: { label: 'Off', button: 'Off' },
    water: { label: 'Hot Water', button: 'Hot water', slider: 'Hot water temperature' },
  },
};

export const HOME = {
  fault: error => `Boiler fault: ${error}`,
  storageClosed: 'The stored settings cannot be read. The thermostat has started with default settings and with heating off. What you set now lasts until the next restart. '
    + 'Restart it once under System. If this notice comes back, use “Reset all settings” there.',
  holds: {
    boost: { name: 'Boost', line: '+2° · 1 h' }, away: { name: 'Away', line: '16°' }, vacation: { name: 'Vacation', line: '10°' },
  },
  boostLine: (warmer, time) => `+${warmer}° · ${time}`, minutes: count => `${count} min`, hours: count => `${count} h`,
  holdLeft: {
    minutes: count => `${count} min left`, hours: count => `${count} h left`, days: count => `${count} d left`, ending: 'ending…', endless: 'On',
  },
  holdGroup: 'Quick actions', tileGroup: 'Boiler telemetry',
  holdFailed: 'Hold request failed',
  holdNext: (name, target, end) => `${name} · ${target}° ${end}`, holdNextLeft: (name, target, left) => `${name} · ${target}° · ${left}`,
  until: time => `until ${time}`, untilCancelled: 'until cancelled',
  scheduleNext: (target, when) => `Auto · ${target}° at ${when}`, tomorrow: 'tomorrow',
  weekdays: ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'],
  sources: { Bluetooth: ' · BT', MQTT: ' · Remote', External: ' · Ext' },
  tiles: { flow: 'Flow', flame: 'Flame', pressure: 'Pressure', outside: 'Outside' },
  units: { flow: '°', flame: '%', pressure: 'bar', outside: '°' },
  water: 'Hot water', waterOff: 'Off', waterOn: target => `On · ${target}°`, waterHeating: target => `Heating · ${target}°`,
  boiler: 'Boiler & OpenTherm', hold: 'Hold', openTherm: 'OpenTherm', roomSensor: 'Room sensor', setpoint: 'CH setpoint',
  holdStatus: (name, target, end) => `${name} ${target}° · ${end}`,
  sensorStatus: (type, state) => `${type} · ${state}`,
  algorithms: ['PID', 'Weather curve', 'Constant', 'Hybrid'],
  setpointStatus: (algorithm, target) => `${algorithm} · ${target}`, setpointOff: 'off',
};

export const WATER = { status: 'Status', temperature: 'Water temperature', state: 'State', off: 'Off', heating: 'Heating', idle: 'Idle' };

export const SETTINGS = {
  discard: 'Discard', save: 'Save changes', saved: 'Saved', saveFailed: reason => `Save failed — ${reason}`,
  loadFailed: reason => `Failed to load settings — ${reason}`, advanced: 'Advanced', help: label => `Help: ${label}`,
  storedPassword: '••••••••  (unchanged)', showPassword: 'Show password', hidePassword: 'Hide password',
  increase: 'Increase', decrease: 'Decrease',
  range({ min, max, whole }) {
    const number = whole ? 'a whole number' : 'a number';
    return min === undefined ? `Enter ${number}` : `Enter ${number} from ${min} to ${max}`;
  },
  hiddenProblem: label => `Not saved — “${label}” has a value that is not possible. Show the field again or discard the changes.`,
};

/** The outside temperature of the heating curve while its source has none. */
export const OUTSIDE = {
  none: 'The outside temperature is missing. The heating curve needs it, so heating stays off until it is back.',
  last: value => `No new outside temperature. Heating goes on with the last value, ${value} °C.`,
  assumed: value => `Outside temperature unknown. Heating goes on as at ${value} °C.`,
  offAfterRestart: 'After a power cut or a restart, heating stays off until the boiler sends a value again.',
  waiting: 'Waiting for the first outside temperature.', chooseAnother: 'The stored source does not exist here, choose another one.',
};

export const HEATING = {
  algorithm: 'Heating algorithm', limits: 'Boiler limits', weather: 'Weather · outside temperature',
  algorithms: [
    [0, 'PID', 'Recommended for most homes. Follows the room temperature'], [3, 'Hybrid', 'By the weather, corrected by the room. Needs an outside temperature'],
    [1, 'Heating curve', 'By the weather, switched by the room'], [2, 'Constant boiler temperature', 'One water temperature, switched by the room'],
  ],
  demand: 'Flow demand now', demandUnknown: 'Live from the boiler', noDemand: 'none', heating: 'heating', satisfied: 'satisfied / off',
  waterNow: (value, state) => `Boiler water now ${value}° · ${state}`,
  hybrid: 'Hybrid settings', hybridHint: 'Governor, calibration, KPIs — dedicated page',
  design: flow => ['Your heating curve gives ', { strong: `${flow} °C` }, ' at −10 °C outside. On the Hybrid page, use Quick setup first, then enter this value as “Flow at −10 °C outside”.'],
  tuning: 'Quick tuning', tuningHint: 'Enters Kp and Ki. Save to use them', tuningHintWithFloor: 'Enters Kp and Ki, Standard also the PID floor. Save to use them',
  standard: 'Standard', gentle: 'Gentle', classic: 'Classic',
  noZero: 'The thermostat ignores 0 here. Enter another number, for example 0.1',
  floorTooLow: lowest => `Enter 0 for none, or at least ${lowest}`, floorTooHigh: (highest, chMax) => `At most ${highest} °C: it has to be 5 °C or more below CH setpoint max (${chMax} °C)`,
  floorAboveRange: highest => `At most ${highest} °C`,
  floorInUse: value => `In use: ${value} °C. CH setpoint max or the boiler allows no more.`, floorNotInUse: 'Not in use: CH setpoint max or the boiler leaves no room for it.',
  floorLowered: floor => (floor ? `Lowered to ${floor} °C, because it has to be 5 °C or more below CH setpoint max` : 'Set to 0, because CH setpoint max leaves no room for it'),
  floorQuestion: chMin => `CH min is ${chMin} °C. If you used the PID floor patch, set this as PID floor instead.`,
  floorDoesNotFit: (chMin, fault) => `CH min is ${chMin} °C. If you used the PID floor patch, set a PID floor above instead. ${chMin} is not possible there: ${fault}.`,
  useAsFloor: 'Use as PID floor', keepFloor: 'Keep',
  noRoomForFloor: chMax => `With CH setpoint max at ${chMax} °C only 0 is possible`,
  bandWrong: 'Heating would switch on and off all the time: “Stop heating at” has to be higher than “Resume heating at”',
  source: 'Source status', noData: 'No data',
  /** Value, name in the list, name in the row "Source status". */
  sources: [
    [0, 'OneWire sensor', 'OneWire probe'], [1, 'OpenTherm outside sensor', 'OpenTherm ID27'], [2, 'MQTT / REST (pushed)', 'MQTT / REST'],
    [4, 'WeatherAPI.com', 'WeatherAPI.com'], [5, 'OpenWeatherMap', 'OpenWeatherMap'], [6, 'Auto (validated OpenTherm sensor)', 'OpenTherm ID27 (auto)'],
  ],
  vendorsSource: 'DIYLESS cloud weather (not available)', unknownSource: 'Unknown source',
  openKey: 'The key and your location are sent to the service unencrypted.',
};

export const CURVE = {
  editor: 'Heating curve editor', editorNote: 'Drag the two circles. Across: outside temperature, cold on the right. Up: water temperature. Both in °C',
  handle: outside => `Flow at ${outside < 0 ? 'minus ' : ''}${Math.abs(outside)} degrees outside`,
};

/** The settings that only ours has (docs/features/F11-moving-in-and-back.md, B2). */
export const EXTRAS = {
  closed: 'The extra settings of Open Thermostat cannot be read or saved. Everything else works.',
  backInUse: names => `In use again from your last time with Open Thermostat: ${names}.`,
  floor: floor => `PID floor ${floor} °C`, boost: (warmerK, minutes) => `Boost +${warmerK} °C for ${minutes} min`,
  names: { burnerProt: 'burner protection', sensorFallback: 'fallback to the built-in sensor', exhaustOther: 'exhaust temperature converted', openWindowEn: 'open window detection off' },
  keep: 'Keep', reset: 'Reset these',
};

export const FALLBACK = {
  since: time => `The room sensor has failed. The built-in sensor has stood in for ${time}.`,
  now: 'The room sensor has failed. The built-in sensor has just taken over.',
  reduced: time => `The thermostat has crashed several times. Bluetooth, MQTT and weather are off for up to ${time}; then it tries again.`, measures: 'The built-in sensor measures the room.',
  repeats: 'The thermometer repeats the same values. Its sensor may be broken: take the battery out and put it in again.',
};

export const SENSOR = {
  source: 'Temperature source', calibration: 'Calibration', failure: 'Sensor failure',
  sources: [
    ['BuiltIn', 'Built-in sensor (AHT20)'], ['External', 'External sensor (via co-processor)'],
    ['Bluetooth', 'Bluetooth thermometer (BLE)'], ['MQTT', 'MQTT / REST — pushed from outside'],
  ],
  paired: 'Paired thermometer', none: 'None', picked: 'Selected',
  scan: 'Scan for thermometers', scanning: 'Scanning…', scanAgain: 'Scan again', listening: 'Listening…', found: count => `${count} found`,
  device: (temperature, humidity, battery, signal) => `${temperature}°C · ${humidity}% · batt ${battery}% · ${signal} dBm`,
  nothingFound: 'Found none. Check the battery of the thermometer, bring it closer and scan again.',
  contactLost: 'The thermostat stopped answering during the scan. Check its power and Wi-Fi, then scan again.',
  scanRefused: 'Scan failed to start',
  push: 'How to push the temperature',
  pushLines: topic => [
    ['MQTT: send the number to ', { code: topic }, '.'],
    ['REST: ', { code: 'POST http://‹device-ip›/api/set' }, ', body ', { code: '{"roomTemp": 21.5}' }, '.'],
    ['A value counts for 15 minutes. Send the next one before that.'],
  ],
};

/** From so many restarts on, the page also says what else can help while the co-processor does not answer. */
const RESTARTS_BEFORE_HINT = 3;

export const SYSTEM = {
  status: 'Status', sensor: 'Room sensor', openTherm: 'OpenTherm', lock: 'Access lock', appearance: 'Appearance', display: 'Display', maintenance: 'Maintenance',
  live: 'Live refresh', liveHint: 'New values below every 2 seconds',
  rows: {
    firmware: 'Firmware', uptime: 'Uptime', restart: 'Last restart', time: 'Device time', wifi: 'Wi-Fi signal', memory: 'Free memory', storage: 'Storage (NVS)',
    state: 'Status', source: 'Source', lastReading: 'Last reading', bleSignal: 'Signal (BLE)', bleBattery: 'Battery (BLE)', bleLoss: 'Packet loss (BLE)', builtIn: 'Built-in sensor',
    link: 'Link', memberId: 'Boiler member ID', boilerMax: 'Boiler max setpoint', pressure: 'CH pressure', outside: 'Outside (OT)', exhaust: 'Exhaust temperature', faultCode: 'Fault code', frameErrors: 'Frame errors',
    chip: 'Co-processor reports', chipRestarts: 'Co-processor',
  },
  exhaustOther: value => `${value}, sent in another format. “Convert exhaust temperature” corrects it: Connectivity, Local MQTT broker, Advanced`,
  sensorWaiting: 'Waiting...', // as the thermostat sends it
  sensorNames: { BuiltIn: 'Built-in' },
  temperature: value => `${value}°C`, pressure: value => `${value} bar`, signal: value => `${value} dBm`, ago: time => `${time} ago`,
  memoryLeft: (free, lowest, fragmented) => `${free} KB · low ${lowest} KB · frag ${fragmented}`,
  chip: ({ chipProgram, chipBoard }) => (chipProgram === null ? 'No answer' : `Program ${chipProgram} · board ${chipBoard}`),
  chipRestarts: (isSilent, count, ago) => [
    isSilent && 'It does not answer.',
    count === 1 && `Restarted once, ${ago} ago.`,
    count > 1 && `Restarted ${count} times, last ${ago} ago.`,
    isSilent && count >= RESTARTS_BEFORE_HINT && 'Unplug the thermostat for 10 seconds.',
  ].filter(Boolean).join(' '),
  battery: text => text.replace('mV', ' mV').replace('; ', ' · '),
  lockNote: 'If you lose the password, type on the USB serial console: prefs set webAuthEn false',
  passwordTooLong: bytes => `The password is too long (${bytes} bytes at most)`,
  passwordMissing: 'Enter a password first, otherwise nothing is protected',
  signOut: 'Sign out on this browser',
  theme: 'Theme', themes: [['light', 'Light'], ['dark', 'Dark'], ['auto', 'Auto']],
  update: 'Firmware update', updateHint: 'Install a new version from a file',
  backup: 'Configuration backup', backupHint: 'All settings in one JSON file. Keep it private: it contains passwords', backupFile: 'thermostat-config.json', download: 'Download', restore: 'Restore…',
  restoreTitle: 'Restore configuration?', restoreText: file => `The settings in "${file}" replace the present ones. What is not in the file stays as it is, only the PID floor becomes 0 then. There is no restart.`, restoreAction: 'Restore',
  restored: 'Configuration restored', understood: 'OK', restoreFailed: reason => `Restore failed — ${reason}`, fileTooLarge: 'The file is larger than 64 KB',
  restart: 'Restart', restartButton: 'Restart…', restartTitle: 'Restart the thermostat?', restarting: 'Restarting…',
  restartText: 'Heating pauses for a moment, then goes on with the same settings. These pages are back after about 20 seconds.',
  restartEndsTrial: 'The version on trial will be removed.',
  wifi: 'Wi-Fi network', wifiHint: 'To see or change it, open Connectivity',
  reset: 'Reset all settings', resetHint: 'Back to the defaults, except for Wi-Fi', resetButton: 'Reset…', resetTitle: 'Reset all settings?',
  resetText: 'All settings go back to their defaults, also the schedule, the passwords and what Hybrid has learned. The Wi-Fi network stays. Without a backup the old settings are lost.', resetAction: 'Reset settings',
  resetClosedText: 'The stored settings cannot be read, so everything stored is erased, the Wi-Fi data too. The thermostat then restarts and has to be set up like a new one. This cannot be undone.',
  resetDone: 'Settings reset',
  orderFailed: 'Request failed', orderRefused: reason => `Request failed — ${reason}`,
};

export const CONNECT = {
  wifi: 'Wi-Fi', network: 'Network', notConfigured: 'Not configured', address: 'Address', loading: '…',
  signal: (rssi, words) => `${rssi} dBm · ${words}`,
  strengths: { strong: 'strong', good: 'good', weak: 'weak', veryWeak: 'very weak' },
  localName: host => `${host}.local`, addressGap: ' · ', someHotspot: 'the thermostat setup hotspot',
  trouble: 'Trouble connecting?', forget: 'Forget this network', forgetButton: 'Forget…',
  forgetHint: 'Deletes the Wi-Fi data and opens the setup hotspot',
  forgetTitle: 'Forget this network?', forgetAction: 'Forget network',
  forgetText: hotspot => `The thermostat restarts and opens its own Wi-Fi "${hotspot}". You cannot reach these pages until you have connected it to a network there. Heating only pauses for the restart.`,
  forgetClosedText: hotspot => `The stored settings cannot be read, so all of them are erased too. Heating stays off until you have set the thermostat up again over its own Wi-Fi "${hotspot}". This cannot be undone.`,
  forgetFailed: reason => `Request failed — ${reason}`,
  resetTitle: 'Wi-Fi reset', restarting: 'Restarting…', status: 'Status',
  steps: hotspot => [
    ['1. The restart takes about 20 seconds.'],
    ['2. On your phone or computer, choose the Wi-Fi network ', { strong: hotspot }, '.'],
    ['3. The setup page should appear. If not, open ', { strong: 'http://192.168.4.1' }, '.'],
  ],
  stillHere: 'Not reset, still in your network',
  stillHereMessage: 'The Wi-Fi was not reset: the thermostat still answers in your network',
  gone: hotspot => `No longer in your network. Look for "${hotspot}"`, done: hotspot => `Finished. Now connect to "${hotspot}"`,
  broker: 'Local MQTT broker', time: 'Time', debug: 'Debug',
  brokerNote: 'Connects the thermostat to Home Assistant or another system in your home. No address: MQTT is off.',
  frameFormats: ['Disabled', 'Plain text', 'JSON', 'Plain text + timestamps', 'JSON + timestamps'],
};

export const SCHEDULE = {
  loadFailed: reason => `Failed to load — ${reason}`, save: 'Save schedule', saved: 'Schedule saved',
  enabled: 'Weekly schedule', enabledHint: 'Sets the room target at the times below', timeZone: 'Time zone',
  dayGroup: 'Day of week', days: { mo: 'Mon', tu: 'Tue', we: 'Wed', th: 'Thu', fr: 'Fri', sa: 'Sat', su: 'Sun' }, points: count => `${count} pts`,
  time: 'Time', temperature: 'Temperature', delete: 'Delete setpoint', empty: ['Nothing is planned for this day: the target stays as it was.', 'You can add a setpoint below.'],
  clash: { title: 'Which schedule counts?', text: 'The setpoints were changed somewhere else after this page was loaded, for example on the thermostat\'s screen. Only one of the two weeks can stay.', stored: 'Use the stored one', own: 'Save this page\'s' },
  add: 'Add setpoint', copy: 'Copy day to…', copyTitle: 'Copy day to', copyAction: 'Copy',
  presets: [['Wake', '06:30', 21], ['Away', '09:00', 17], ['Comfort', '17:00', 21.5], ['Sleep', '22:30', 16]],
  limited: (target, isTooHigh) => `Counts as ${target}°, because “Room dial ${isTooHigh ? 'max' : 'min'}” on the Heating page is ${target} °C`,
  preset: (time, target) => `${time} · ${target}°`, custom: 'Custom setpoint', taken: time => `There is already a setpoint at ${time}`,
};

export const LOGIN = {
  wordMark: ['Open', 'Thermostat'], // the second half is blue
  intro: ['This thermostat is protected.', 'Enter the device password.'],
  password: 'Device password', signIn: 'Sign in',
  wrong: 'Wrong password — try again', failed: reason => `Sign-in failed — ${reason}`, locked: seconds => `Too many wrong passwords. Try again in ${seconds} s`,
  unreachable: 'Device unreachable — check your connection',
  foot: 'Password lost? Type on the USB serial console: prefs set webAuthEn false',
};

export const UPDATE = {
  installed: 'Installed version', installing: 'Installing',
  starting: 'Starting…', percent: value => `${value}%`, restarting: 'Restarting…', failed: 'Failed',
  keepPowered: 'Leave the power on. The thermostat restarts by itself at the end.',
  done: 'The update is installed. This page opens again when the thermostat answers.',
  kept: 'The version from before is still running. You can repeat the update.', failedMessage: 'Update failed. The version from before is still running',
  chip: 'STM32 co-processor', image: 'Firmware image', imageHint: 'A .bin file of up to 64 KB',
  flash: 'Flash the co-processor', upload: 'Upload…', chooseFirst: 'Choose a firmware file first', tooLarge: 'File exceeds 64 KB',
  flashTitle: 'Flash the STM32 co-processor?', flashText: 'The thermostat cannot control the boiler until this is done. Leave the power on.', flashAction: 'Flash',
  uploading: 'Uploading…', uploaded: 'Done', flashed: 'Co-processor flashed', uploadFailed: reason => `Upload failed — ${reason}`,
  uploadAgain: 'You can upload the file again. Heating may stay off until an upload succeeds.',
};
