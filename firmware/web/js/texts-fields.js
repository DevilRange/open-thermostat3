// Names, hints and help of the settings (spec 03e, 6 and 8).

/** Label, and where there is one: hint, placeholder, help (section 8). Line breaks in a help text are kept. */
export const FIELDS = {
  memberId: {
    label: 'Member ID override',
    help: 'The number with which the thermostat introduces itself to the boiler. Change it only if the boiler requires it.\nRange: 0–255. Default: 255.',
  },
  webAuthEn: {
    label: 'Protect this interface', hint: 'These pages open only with the password',
    help: 'Also for the addresses under /api, where programs send the password as a Bearer token.\nA sign-in ends after 7 days without use, after 30 days or with a restart.\nPassword lost: type prefs set webAuthEn false on the USB serial console.\nDefault: off.',
  },
  webAuthPass: { label: 'Device password', help: 'Opens these pages. The thermostat keeps only a salted hash of it. A new one signs out every browser.' },
  dispActBrightness: { label: 'Brightness', help: 'Brightness of the screen in use.\nRange: 0–255. Default: 255.' },
  dispDimBrightness: { label: 'Dimmed brightness', help: 'Brightness after the time for dimming.\nRange: 0–255. Default: 150.' },
  dispDimTimeout: { label: 'Dim after', hint: '0 = never dim', help: 'Time without a touch until the screen dims.\nRange: 1–255 s, 0 = never. Default: 30 s.' },
  dispOffTimeout: {
    label: 'Screen off after', hint: '0 = always on',
    help: 'Time without a touch until the screen goes off.\nRange: 1–255 s, 0 = never. Default: 60 s.',
  },
  sensorMode: {
    label: 'Measure room temperature with',
    help: 'Built-in: the sensor in the thermostat.\nExternal: a sensor wired to it.\nBluetooth: a thermometer such as the Xiaomi LYWSD03MMC.\nMQTT / REST: your home automation, at least every 15 minutes.',
  },
  sensorFallback: {
    label: 'Use the built-in sensor if this one fails',
    help: 'The thermostat’s own sensor takes over until the chosen one has worked again for 5 minutes.\nWorth switching on if the thermostat hangs in a heated room. If it hangs where the heating does not reach, leave it off: it would heat without end while the room sensor is missing.\nDefault: off. Off: a failed sensor is handled as set below under “Sensor failure”.',
  },
  intSensorOffset: {
    label: 'Built-in sensor offset',
    help: 'Added to the temperature of the built-in sensor if it always reads too high or too low.\nThe wired sensor shares this setting: check it after changing the source.\nRange: −6.3 to 6.3 °C in steps of 0.05. Default: 0.',
  },
  wiredSensorOffset: {
    label: 'Wired sensor offset',
    help: 'Added to the temperature of the wired sensor if it always reads too high or too low. If it also measures outside, only “Outside sensor offset” counts.\nThe built-in and the wired sensor share this setting: check it after changing the source.\nRange: −6.3 to 6.3 °C in steps of 0.05. Default: 0.',
  },
  heatOnSensorFailure: {
    label: 'Keep heating on sensor failure',
    help: 'Goes on heating with a fixed water temperature if the room sensor fails. Off: heating stops.\nDefault: off.',
  },
  sensorFailureSp: { label: 'Fallback CH setpoint', help: 'Water setpoint while the room sensor has failed.\nRange: 1–80 °C. Default: 45 °C.' },
  sensorFaultChangeThreshold: {
    label: 'Fault: change threshold',
    help: 'For the wired sensor. Largest believable change between two readings. A bigger jump counts as a bad reading.\nRange: 0–10 °C. Default: 1.5 °C.',
  },
  sensorFaultCountIgnore: {
    label: 'Fault: readings to tolerate',
    help: 'For the wired sensor. How many bad readings in a row are accepted before the sensor counts as failed.\nRange: 0–10. Default: 3.',
  },
  heatingAlgorithm: {
    label: 'Algorithm',
    help: 'How warm the heating water is.\nPID: by the room temperature. Suits most homes and needs no outside temperature.\nHybrid: by the weather, corrected by the room. Can suit homes that react slowly, and heat pumps. It needs an outside temperature and more settings, on a page of its own. Not yet tried with a real boiler in this firmware.\nHeating curve: by the weather. Needs an outside temperature.\nConstant boiler temperature: always the same.\nWith the mode Off only Hybrid still protects the house from frost. When you are away in winter, leave the mode on Heat and choose Vacation on the Home page.\nDefault: PID.',
  },
  pidKp: {
    label: 'Proportional gain (Kp)',
    help: 'How many degrees warmer the water gets per degree that the room is too cold. Too high: overshoot and short burns. Too low: a cold room warms up slowly.\nUsual: 10 to 30. Default: 20 (30 in the original and before 1.1.0).',
  },
  pidKi: {
    label: 'Integral gain (Ki)',
    help: 'How fast a lasting difference to the target is made up for, in °C of water per °C and second. Too high: the room swings around the target. Too low: it takes hours to get there. Values from other projects often have another unit.\nUsual: 0.003 to 0.01. Default: 0.005 (0.01 in the original and before 1.1.0).',
  },
  pidFloor: {
    label: 'PID floor', hint: '0 = none',
    help: 'The lowest water temperature the PID works with. If the room needs less, heating switches off until it needs heat again.\n'
      + 'Radiators: 25 to 35 °C. Underfloor heating: 25 to 30 °C. Higher: the room warms up a little faster. '
      + 'Above about 40 °C the water is often warmer than needed, but in some homes the burner starts less often.\n'
      + 'It has to be at least 5 °C below CH setpoint max. Range: 10–60 °C, 0 = none. Default: 25 (0 before 1.1.0).\nIf you come from the firmware with the PID floor patch, enter your CH min here.',
  },
  curveOffset: {
    label: 'Curve offset',
    help: 'Water setpoint at 0 °C outside: setpoint = offset + slope × outside temperature.\nRange: 20–80 °C. Default: 54 °C.',
  },
  curveSlope: {
    label: 'Curve slope',
    help: 'Change of the water setpoint per degree outside. Usually negative: colder outside, warmer water. 0 = always the same.\nDefault: −1.2 (radiators); underfloor −0.6 to −0.8.',
  },
  constFlow: {
    label: 'Boiler flow temperature',
    help: 'Water setpoint whenever the room needs heat. Shares its storage with the offset of the heating curve.\nRange: 20–80 °C. Default: 54 °C.',
  },
  hysteresisTop: {
    label: 'Stop heating at', hint: 'Relative to room target',
    help: 'Heating stops when the room is this much above its target. Must be higher than the value for resuming.\nRange: −10 to 10 °C. Default: 0.15 °C.',
  },
  hysteresisBot: {
    label: 'Resume heating at', hint: 'Relative to room target',
    help: 'Heating starts again when the room is this far from its target; negative = below it.\nRange: −10 to 10 °C. Default: −0.15 °C.',
  },
  pidIntegral: {
    label: 'PID integral term (live)',
    help: 'The part of the PID that has built up over time and makes up for a lasting difference. It survives a restart. Normally leave it alone.',
  },
  chMax: {
    label: 'CH setpoint max', hint: '0 = no limit',
    help: 'The water setpoint never goes above this, whatever the algorithm says. Set it for underfloor heating without its own mixing valve (for example 45 °C): too hot water can damage the floor.\nRange: 0–80 °C, 0 = no limit. Default: 0.',
  },
  chMin: {
    label: 'CH setpoint min', hint: '0 = disabled',
    help: 'While heating, the water setpoint never goes below this. Values below 10 °C count as 0.\nRange: 0–80 °C, 0 = off. Default: 0.',
  },
  maxRelModLevel: { label: 'Max modulation', help: 'Highest burner power the boiler may use (OpenTherm message 14).\nRange: 0–100 %. Default: 100 %.' },
  loopMaxRelModLevel: { label: 'Re-send modulation cap every loop', help: 'Sends the limit again all the time, for boilers that forget it.\nDefault: on.' },
  roomSpStep: { label: 'Room dial step', help: 'Step of the room dial on the Home page.\nRange: 0.1–1 °C. Default: 0.5 °C.' },
  roomSpMin: { label: 'Room dial min', help: 'Lowest room temperature that can be set: with the dial on the Home page, Away, Vacation, Home Assistant and the schedule. A lower one counts as this one.\nRange: 5–30 °C. Default: 5 °C.' },
  roomSpMax: { label: 'Room dial max', help: 'Highest room temperature that can be set: with the dial on the Home page, Boost, Home Assistant and the schedule. A higher one counts as this one.\nRange: 5–30 °C. Default: 30 °C.' },
  boostDelta: { label: 'Boost: warmer by', help: 'Used by the Boost button on Home: how much warmer than the target.\nRange: 0.5–5 °C. Default: 2 °C.' },
  boostMinutes: { label: 'Boost: duration', help: 'Used by the Boost button on Home: how long it stays warmer.\nRange: 15–720 min. Default: 60 min.' },
  outsideSource: {
    label: 'Outside temperature source',
    help: 'For Heating curve and Hybrid.\nOneWire: a sensor wired to the thermostat.\nOpenTherm: the boiler (message 27).\nMQTT / REST: your home automation, at least every 15 minutes.\nWeatherAPI, OpenWeatherMap: need a key and your location.\nAuto: the boiler, once its value has proven usable.\nDefault: Auto.',
  },
  weatherApiKey: { label: 'WeatherAPI.com key', help: 'Your key for weatherapi.com.' },
  openWeatherMapApiKey: { label: 'OpenWeatherMap key', help: 'Your key for OpenWeatherMap.' },
  useFeelsLikeTemp: { label: 'Use “feels like” temperature', help: 'Uses the “feels like” temperature of the weather service instead of the measured one.\nDefault: off.' },
  locationLat: { label: 'Latitude', help: 'Place for the weather service. A map app shows the coordinates.' },
  locationLng: { label: 'Longitude', help: 'Place for the weather service. A map app shows the coordinates.' },
  extSensorOffset: {
    label: 'Outside sensor offset',
    help: 'Added to the outside temperature of the boiler or of the wired sensor.\nRange: −6.3 to 6.3 °C. Default: 0.',
  },
  mqttAddress: {
    label: 'Broker address', placeholder: 'e.g. 192.168.1.10 or homeassistant.local',
    help: 'Name or address of your MQTT broker, for example the one of Home Assistant. Empty = MQTT off.',
  },
  mqttPort: { label: 'Port', help: 'Port of the broker.\nRange: 1–65535. Default: 1883.' },
  mqttUser: { label: 'Username', help: 'User name for the broker, if it asks for one.' },
  mqttPassword: { label: 'Password', help: 'Password for the broker. An empty field keeps the stored one.' },
  mqttUseTls: { label: 'Use SSL/TLS', help: 'Encrypted connection to the broker.\nDefault: off.' },
  mqttConnectionTimeout: {
    label: 'Connection timeout',
    help: 'How long the thermostat waits for the broker. Up to 1000 ms counts as 10 s, which is what the original always waits.\nDefault: 200 ms, so 10 s.',
  },
  mqttHaStatePeriod: { label: 'HA state period', help: 'Time from one report to Home Assistant to the next.\nRange: 1–255 s. Default: 5 s.' },
  mqttUseUniqueTopics: {
    label: 'Unique topics (add MAC)',
    help: 'Puts the device\'s address into every topic, so that two thermostats can share one broker. After a change, everything that uses the old topics has to be adapted.\nDefault: on.',
  },
  exhaustOther: {
    label: 'Convert exhaust temperature', hint: 'This boiler reports the exhaust temperature in another format. If you convert it in Home Assistant, remove that first.',
    help: 'Some boilers send a number 256 times too high, for example 14080 instead of 55 °C. The thermostat finds out by itself which format it is; until it is sure, it sends no value. Only for MQTT: these pages do not show it. If your boiler does that and the switch is off, the System page says so.\nDefault: off.',
  },
  otMqttPub: { label: 'OpenTherm frame publishing', help: 'Sends every OpenTherm message to the topic ~/otlog, for troubleshooting.\nDefault: Disabled.' },
  sntpServer1: { label: 'SNTP server 1', placeholder: 'blank = pool.ntp.org', help: 'Own time server. Empty = pool.ntp.org.' },
  sntpServer2: { label: 'SNTP server 2', placeholder: 'blank = time.nist.gov', help: 'Second time server. Empty = time.nist.gov.' },
  sntpServer3: { label: 'SNTP server 3', placeholder: 'blank = time.google.com', help: 'Third time server. Empty = time.google.com.' },
  otSerialOut: {
    label: 'OpenTherm serial log',
    help: 'Writes every OpenTherm message to the USB serial console in the format of the OpenTherm Gateway, for troubleshooting.\nDefault: off.',
  },
};

/** Settings that the thermostat could not write (F11, B2), by the names of /system-status. */
export const NOT_SAVED = {
  text: (names, hasSchedule) => `Not saved: ${names}. After a restart the old value is back.${hasSchedule ? ' If the storage is full, a shorter schedule helps.' : ''}`,
  wifi: 'Not saved: Wi-Fi network. After a restart the thermostat may not join it. Choose it again on the WiFi page of its screen.',
  names: {
    schedule: 'schedule', scheduleEn: 'schedule on or off', tz: 'time zone', tzId: 'time zone', tempSource: 'temperature source', bleSensorAddr: 'Bluetooth thermometer',
    modLevel: FIELDS.maxRelModLevel.label, loopMaxModLvl: FIELDS.loopMaxRelModLevel.label,
    roomSp: 'room target', manualSetpoint: 'manual target', chMode: 'heating mode', dhwSp: 'hot water target', dhwMode: 'hot water mode',
    burnerProt: 'burner protection', bpRest: 'burner protection', bpLimit: 'burner protection',
  },
};
