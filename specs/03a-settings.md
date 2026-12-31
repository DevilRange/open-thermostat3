# 03a Settings

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator, `specs/vectors/03-settings.json` (list names in *italics*);
[C] = read in the machine code, with the address; [W] = web page of the original (source V27 in `docs/sources.md`). K numbers: `docs/research/known-bugs.md`.
Schedule and hold: 03b. HTTP: 03c. MQTT: 03d.

## 1. Purpose

100 settings live in one object in RAM and in flash (NVS). A user who switches to our firmware keeps the flash contents, so **names, types and
encodings below must be kept exactly**. The JSON names of the API are different from the storage names; both are listed.

## 2. Inputs and outputs

| In | Out |
|---|---|
| web page and API (03c), WebSocket (03c), MQTT commands (03d), display (05), serial console (section 4.8), schedule and hold (03b), cloud (out of scope) | values for all other parts, change notice, NVS, backup file |

## 3. State

- One entry per setting: value, "changed since last save" flag, change flag for readers.
- One change counter for all settings. It goes up when a setter stores a *different* value. Floats that differ by less than 0.000001 count as equal [C 4200ee68].
- One save time: set by the first unsaved change.

## 4. Behaviour

### 4.1 Storage

NVS partition `nvs`, namespace `ot-thermostat`. Key = name in the tables [E *items*, *storage_write*].

| Type | NVS entry | Bytes |
|---|---|---|
| bool | u8 | 0 or 1 |
| u8 | u8 | the two sensor offsets are signed: 236 = -20 = -1.0 K |
| i32 | i32 | |
| float | **blob of 4 bytes** | IEEE 754, little endian: 35.0 = `00 00 0c 42` |
| str | string | at most 3999 characters (NVS limit) [C 420a334c, E *long_schedule*] |

Loading at start [E *storage_load*]:

1. Missing entry, or entry of another type: default value.
2. A stored `chMin` of 500 is used as 500.
   **Ours:** a value that makes no sense is not used (`docs/design-decisions.md`, no. 59); a log line names its key, and the entry stays until the setting is saved. Our own settings are not here but in the area `nvs1` (F11, B.2).
3. Migrations, before everything else:
   - `floorModeHi` and `floorModeLo` are erased. `floorModeTemp` (float) becomes `chMin` (not a number: 0) and is erased.
   - `mqttIdTopics` missing: written at once. Off if `mqttIp` holds a broker (old installation keeps its topics), on otherwise. An entry of another type counts as there: nothing is written, and the default (on) is used, also with a broker [E].
4. There is no version number in the storage.

Two other namespaces: `ot-hold` (03b) and `wifi-recover` with `rstPending` (queued Wi-Fi reset, 05). Wi-Fi name and password are in the area of ESP-IDF, not here [C].

### 4.2 Saving

- If the storage cannot be opened at the start, the unit never gets as far as working: 05e, section 3.1.
- 5000 ms after the **first** unsaved change all changed settings are written, each followed by a commit. Later changes do not move this time [E *save_times_ms*].
- The original starts these 5000 ms only when "nothing unsaved" turns into "something unsaved". A change between the write and the next look (at most one pass of the main loop) leaves something unsaved for good, and nothing is saved any more until a restart (B154, K42) [E `netfaults.py saving`].
- The original clears a setting's mark after writing it, so a change during the write is lost at the next restart (B154) [C 4212037c].
- **Ours (B154):** a save is due as long as something is unsaved, 5000 ms after the first change since the last save. The mark is cleared before the value is read for writing.
- A write that fails is logged and the setting counts as saved. Other settings are still saved, then and later [E *long_schedule*].
  **Ours (B165):** it is named on page and screen, stays in use, and is tried again after an hour, before a restart that was asked for, and 5 s after it is changed.
- **Ours (B190, B191; `design-decisions.md`, no. 59),** the order of a save: our settings, `chMode` if it is "off", the others in the order of section 3, at last `mqttIdTopics` and `webAuthEn` if it is on. `webAuthEn` = on is not written without a stored hash of 96 digits, a hash that is taken away not before "off" is stored; both count as refused until then.
  A default that is refused is stored by erasing the entry (not `mqttIdTopics`, not ours).
- A power cut within the 5 s loses the change. A restart by `/restart` comes after 0.7 s and does not wait for the save: see defect 3a-4.

### 4.3 What a change triggers

Main loop, next pass after the counter changed [C 4200f098, 4202c34c]:

| Always | |
|---|---|
| control values (mode, limits, hot water, algorithm, sensor source) | taken over at once |
| Home Assistant discovery, state, availability | sent again (03d) |
| WebSocket | status message after 10 ms |

| Only if this changed | Then |
|---|---|
| broker address, port, TLS, user, password | MQTT client reconnects within 250 ms; empty address stops it. No restart needed [C 4201a49c] |
| `mqttIdTopics` | messages go to the new topics and are announced there. The next pass breaks the connection; it is made again after 10 s, and the new command topics are subscribed. Only the outside value by MQTT keeps the old topic until a restart (3d-11, B141) |
| time servers, `tz` | time service set up again [C 4202cdb8] |
| `flowAtDesign` by more than 0.01 | the learned curve is cleared (`learnFad` = 0) [C 4202c34c]; ours: not if the same restore brings a `learnFad` (B185) |
| `schedule`, `scheduleEn` | 03b |
| `webAuthPass` | all sessions end [E, 03c] |

Learned values (`learn*`, `cap*`) are copied into the settings once an hour [C 4202c34c], so at most an hour of learning is lost at a power cut.

### 4.4 The settings

"Web page offers" is what the page of the original lets a user enter [W]. What the firmware accepts is in 4.5 and is **much wider**.
API field = name in `/save-config` and in the MQTT command `config`; (a) `/save-max-mod-level`, (b) `/save-member-id`, (c) `/save-sensor-config`, (d) `/save-schedule`.
The order of the backup file is the order of *items* in the vectors.

**Heating control**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `chMode` | str | `off` |  | off heat manual cool | WebSocket, MQTT | heating mode |
| `roomSp` | float | 21 | °C | roomSpMin..roomSpMax | WebSocket, MQTT | room setpoint |
| `manualSetpoint` | float | 50 | °C | CH min..CH max | WebSocket, MQTT | water setpoint of the mode manual |
| `HeatingAlgo` | u8 | 0 |  | 0..3 | `heatingAlgorithm` | 0 PID, 1 heating curve, 2 constant, 3 Hybrid |
| `pidKp` | float | 30 |  | 0..99 / 0.1 | `pidKp` | PID, spec 01 |
| `pidKi` | float | 0.01 |  | 0..1 / 0.001 | `pidKi` | PID, spec 01 |
| `HysteresisTop` | float | 0.15 | K | -10..10 / 0.1 | `hysteresisTop` | switch-off offset, spec 01 |
| `HysteresisBot` | float | -0.15 | K | -10..10 / 0.1 | `hysteresisBot` | switch-on offset, spec 01 |
| `CurveOffset` | float | 54 | °C | 20..80 / 0.5 | `curveOffset` | heating curve, spec 01 |
| `CurveSlope` | float | -1.2 | K/K | step 0.1 | `curveSlope` | heating curve, spec 01 |
| `chLimit` | float | 0 | °C | 0..80 | `chMax` | CH max; 0 = none |
| `chMin` | float | 0 | °C | 0..80 | `chMin` | CH min; 0 = none, 0 < x < 10 becomes 0 |
| `roomTempFilter` | float | 0.00833 |  | not on the page | - | factor of the room temperature filter, spec 01 |
| `heatSensFail` | bool | off |  | on/off | `heatOnSensorFailure` | keep heating when the room sensor fails |
| `sensorFailSp` | float | 45 | °C | 0..80 | `sensorFailureSp` | water setpoint in that case |
| `modLevel` | i32 | 100 | % | 0..100 | `maxRelModLevel` (a) | highest burner modulation (message 14) |
| `loopMaxModLvl` | bool | on |  | on/off | `loopMaxRelModLevel` (a) | repeat message 14 all the time |
| `memberId` | i32 | 255 |  | 0..255 | `memberId` (b) | controller member ID (message 2) |

**Hot water**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `dhwMode` | str | `water` |  | off water | WebSocket, MQTT | hot water on or off |
| `dhwSp` | float | 60 | °C | web dial | WebSocket, MQTT | hot water setpoint |

**Room setpoint limits**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `RoomSpStep` | float | 0.5 | K | 0.1..1 | `roomSpStep` | step of the display and of HA |
| `RoomSpMin` | u8 | 5 | °C | 5..30 | `roomSpMin` | lowest setpoint offered |
| `RoomSpMax` | u8 | 30 | °C | 5..30 | `roomSpMax` | highest setpoint offered |

**Hybrid (spec 04)**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `applType` | u8 | 0 |  | 0..3 | `applType` | kind of emitter |
| `flowAtDesign` | float | 55 | °C | 28..85 | `flowAtDesign` | flow at the design outside temperature |
| `emitExp` | float | 1.25 |  | 1..1.4 / 0.05 | `emitExp` | emitter exponent |
| `trimAuth` | float | 8 | K | 0..15 | `trimAuth` | largest trim |
| `kpBase` | float | 2.5 |  | 1..5 / 0.5 | `kpBase` | trim gain |
| `minBurnSec` | i32 | 180 | s | 60..900 | `minBurnSec` | shortest burn |
| `minOffSec` | i32 | 300 | s | 60..900 | `minOffSec` | shortest pause |
| `maxCyclesH` | i32 | 6 | 1/h | 2..12 | `maxCyclesH` | most burner starts an hour |
| `dmRelease` | float | 30 | K min | 0..120 | `dmRelease` | deficit that releases a burn |
| `rampLimit` | float | 1.5 | K/min | 0.3..3 / 0.1 | `rampLimit` | setpoint ramp |
| `condTarget` | float | 52 | °C | 0..58 | `condTarget` | return temperature to stay below |
| `heatLimitD` | float | 3 | K | 0..8 | `heatLimitD` | heating limit below the room setpoint |
| `quickSetback` | bool | on |  | on/off | `quickSetback` | fast setback |
| `frostProt` | bool | on |  | on/off | `frostProt` | frost protection |
| `frostTemp` | float | 6 | °C | 2..10 | `frostTemp` | its room temperature |
| `outFilterH` | float | 2 | h | 0.5..6 / 0.5 | `outFilterH` | outside temperature filter |
| `bldTimeConstH` | float | 25 | h | 5..60 | `bldTimeConstH` | time constant of the building |
| `emitterCap` | float | 0 | °C | 0..60 | `emitterCap` | highest flow for the emitter; 0 = none |
| `boilerFloor` | float | 0 | °C | 0..60 | `boilerFloor` | lowest flow; 0 = none |
| `pwmLowLoad` | bool | on |  | on/off | `pwmLowLoad` | pulsing at low load |
| `pwmId14Zero` | bool | off |  | not on the page | - | see spec 04 |
| `adaptCurve` | bool | on |  | on/off | `adaptCurve` | learn the curve |
| `optStart` | bool | on |  | on/off | `optStart` | optimum start; also with PID, 03b |
| `maxPreheatMin` | i32 | 180 | min | 30..360 | `maxPreheatMin` | longest early start |
| `legionellaEn` | bool | off |  | on/off | `legionellaEn` | weekly hot water boost |
| `legionellaDay` | i32 | 0 |  | 0 = Sunday .. 6 | `legionellaDay` | its day |
| `learnFad` | float | 0 | °C | learned, 28..85 or 0 | - | flow at design |
| `learnM0` | float | 30 | min/K | learned | - | warm-up rate, 03b |
| `learnTflow` | float | 0 |  | learned | - | spec 04 |
| `learnOpv` | float | 0 |  | learned | - | spec 04 |
| `learnDemandH` | float | 0 | h | learned | - | spec 04 |
| `capUnsup` | i32 | 0 |  | learned | - | message IDs the boiler does not know (bits) |
| `capQuar` | i32 | 0 |  | learned | - | message IDs in quarantine (bits) |
| `capKey` | i32 | 0 |  | learned | - | identity of the boiler the two belong to |

**Room and outside sensors**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `tempSource` | i32 | 0 |  | 0..3 | `mode` (c) | 0 BuiltIn, 1 MQTT, 2 Bluetooth, 3 External |
| `bleSensorAddr` | str | empty |  | from the scan | `selectedDevice` (c) | Bluetooth address |
| `IntSensOffs` | u8 | 0 | 0.05 K | -6.3..6.3 K / 0.05 | `intSensorOffset` | offset of the built-in sensor |
| `ExtSensOffs` | u8 | 0 | 0.05 K | -6.3..6.3 K / 0.05 | `extSensorOffset` | offset of the wired sensor and of message 27 |
| `OwFaultThrsh` | float | 1.5 | K | 0..10 / 0.1 | `sensorFaultChangeThreshold` | no effect in 3.0.0 (spec 01, H16) |
| `OwFaultCntIgn` | i32 | 3 |  | 0..100 | `sensorFaultCountIgnore` | no effect in 3.0.0 (spec 01, H16) |
| `OutTempSrc` | u8 | 6 |  | 0..6 | `outsideSource` | 0 wired, 1 OpenTherm, 2 MQTT, 3 DIYLESS service (ours: kept, takes the boiler's value; 4.9), 4 WeatherAPI, 5 OpenWeatherMap, 6 Auto (same as 1) |
| `usePerceivTemp` | bool | off |  | on/off | `useFeelsLikeTemp` | use the "feels like" value of the weather services |
| `locationLat` | float | 0 | ° |  | `locationLat` | place for the weather services |
| `locationLng` | float | 0 | ° |  | `locationLng` | same |
| `weatherApi` | str | empty |  |  | `weatherApiKey` | key for WeatherAPI |
| `openWeatherApi` | str | empty |  |  | `openWeatherMapApiKey` | key for OpenWeatherMap |

**Schedule and clock**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `scheduleEn` | bool | off |  | on/off | `skd_en` (d) | schedule on |
| `schedule` | str | `{}` |  | 03b | `skd` (d) | weekly schedule as JSON text |
| `tzId` | i32 | 353 |  | list index | `tz_id` (d) | time zone number; for the page only |
| `tz` | str | `CET-1CEST,M3.5.0,M10.5.0/3` |  |  | `tz` (d) | POSIX time zone rule; this is what counts |
| `sntpSrv1` | str | empty |  |  | `sntpServer1` | time server; empty = pool.ntp.org |
| `sntpSrv2` | str | empty |  |  | `sntpServer2` | empty = time.nist.gov |
| `sntpSrv3` | str | empty |  |  | `sntpServer3` | empty = time.google.com |

**MQTT**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `mqttIp` | str | empty |  |  | `mqttAddress` | broker name or address; empty = MQTT off |
| `mqttPort` | i32 | 1883 |  | 1..65535 | `mqttPort` |  |
| `mqttUser` | str | empty |  |  | `mqttUser` |  |
| `mqttPass` | str | empty |  |  | `mqttPassword` |  |
| `mqttUseTls` | bool | off |  | on/off | `mqttUseTls` | TLS with certificate and name check |
| `mqttIdTopics` | bool | on |  | on/off | `mqttUseUniqueTopics` | device ID in the topics |
| `mqttTimeout` | i32 | 200 | ms | >= 0 | `mqttConnectionTimeout` | stored, **used nowhere** |
| `HaStatePeriod` | u8 | 5 | s | 1..255 | `mqttHaStatePeriod` | state interval |
| `OtMqttOut` | u8 | 0 |  | 0..4 | `otMqttPub` | OpenTherm log to MQTT, 03d |

**Display**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `DispActBright` | u8 | 255 |  | 0..255 | `dispActBrightness` | brightness in use |
| `DispDimBright` | u8 | 150 |  | 0..255 | `dispDimBrightness` | brightness when dimmed |
| `DispDimTout` | u8 | 30 | s | 0..255 | `dispDimTimeout` | time to dim |
| `DispOffTout` | u8 | 60 | s | 0..255 | `dispOffTimeout` | time to off; 0 = never |

**System**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `webAuthEn` | bool | off |  | on/off | `webAuthEn` | password for the web page |
| `webAuthHash` | str | empty |  |  | `webAuthPass` | 96 hex characters: 16 bytes salt, then SHA-256 of salt + password |
| `otPrint` | bool | off |  | on/off | `otSerialOut` | OpenTherm log on the serial console |
| `telemetryEn` | bool | on |  | on/off | `telemetryEn` | telemetry to the vendor |
| `sleepDisable` | bool | off |  | console only | - | no light sleep |
| `OtaMark` | str | empty |  |  | - | mark of a running update |

**Vendor cloud (out of scope, keep the keys)**

| Key | Type | Default | Unit | Web page offers | API field | Meaning |
|---|---|---|---|---|---|---|
| `remoteJwt` | str | empty |  |  | - | login token |
| `remoteBrkUri` | str | empty |  |  | `remoteBrokerUri` | own broker for the remote connection |
| `remoteUser` | str | empty |  |  | `remoteUser` |  |
| `remotePass` | str | empty |  |  | `remotePassword` |  |
| `rmtTopicPfx` | str | empty |  |  | `remoteTopicPrefix` |  |
### 4.5 What `/save-config` accepts

Same rules for the MQTT command `config`. The answer is always 200 "OK", also when nothing was accepted [E *save_config_fields*, *save_config_limits*]. Ours: 400 for broken JSON (03c, 3c-2), for a password that is too long, and for fields that were left out; the text names them, the rest is saved (decision 53, B157).

- Every field is optional. Unknown fields and fields of a wrong JSON type are ignored without a message. A number as text (`"35"`) is a wrong type.
- bool: only `true` or `false`.
- u8: whole numbers 0 to 255. `mqttHaStatePeriod` 0 is refused.
- i32: every whole 32-bit number, **negative too**. `2.0` is ignored.
- float: every finite number, except in the table [E `03-json-forms.json`]. Ours: also what no. 59 of the design decisions refuses is ignored; a number beyond the range of a float is ignored everywhere, also in a restore (4.9).
- str: every text, also empty. `mqttPassword`: empty is ignored, so it can be replaced but not cleared. `remotePassword`: empty is accepted.

| Field | Firmware | Page |
|---|---|---|
| `sensorFaultCountIgnore` | whole number 0 to 10 | 0 to 100: **differs**; larger numbers are ignored without a word. Ours: the page offers 0 to 10, because the setting now works (spec 01, H16) and 100 bad reports could hide a broken sensor for half an hour |
| `sensorFaultChangeThreshold` | 0 to 10 | same |
| `roomSpStep` | 0.01 to 1 | 0.1 to 1 |
| `roomSpMin`, `roomSpMax` | 5 to 30, fraction cut off (5.9 gives 5). No check that min < max. `roomSp` is not moved into the new range. Ours (B60, B86): it is moved when somebody changes the limits or restores a backup. At a start only the value in use is limited (one above 30 counts as 21, and a stored `roomSpMax` above 30 as 30, design decision 59): page, screen, hold and control get the same one, and the stored `roomSp` stays until somebody or the schedule sets a target, also the one in use, or somebody changes the limits | 5 to 30 |
| `intSensorOffset`, `extSensorOffset` | -6.3 to 6.3 K, stored in steps of 0.05 K, nearest step, a half step goes towards 0 (0.025 gives 0, 0.075 gives 1; *sensor_offset_steps*) | same |
| `sensorFailureSp` | any except 0, which is ignored | 0 to 80 |
| `chMin`, `chMax` | next section | 0 to 80 |
| `pidIntegral` (not stored) | 0 is ignored. -15 to 15 sets the trim of Hybrid, other values the integral of the PID. Both are limited to their current range (`03-http.json`, *save_config_pidIntegral*) | step 0.1 |
| `webAuthPass` | not empty: new salt and hash, all sessions end. Empty: ignored. Ours: more than 241 bytes of UTF-8 (after the escapes): 400 `The password is too long (241 bytes at most)`, nothing of the request is stored, sessions stay; MQTT `config`: the same without an answer, one log line (B111) | |
| `webAuthEn` | `true` only counts if a password is stored or comes in the same request; `false` always | |
| `otLogStream` | bool, only by MQTT, not stored: stream for the vendor's tools until restart (03d, 4.5); the log to `~/otlog` depends only on `OtMqttOut` | - |

`/config-state` returns the current values under the same names, with these exceptions: the flag `heatOnSensorFailure` is returned as **`heatOnSensorFail`**; passwords are
not returned, only `mqttHasPassword`, `remoteHasPassword`, `webAuthHasPass`; the offsets are in K [E].

### 4.6 CH min, CH max and the manual setpoint

Processed in this order [C 420312b8, E *save_config_effects*]:

1. `chMin` = x: below 10 becomes 0. If `chLimit` > 0 and x > `chLimit`: stored value = `chLimit`. Then, if `manualSetpoint` < x (x as sent), `manualSetpoint` = x.
2. `chMax` = y: stored as sent. If `manualSetpoint` > y, `manualSetpoint` = y. `chMin` is not touched, even if it is now above `chMax`.

| Before | Sent | After |
|---|---|---|
| `chLimit` 45, `manualSetpoint` 50 | `chMin` 60 | `chMin` 45, `manualSetpoint` 60 |
| defaults | `chMin` 50, `chMax` 40 | `chMin` 50, `chLimit` 40, `manualSetpoint` 40 |
| defaults | `chMax` 0 (no limit) | `manualSetpoint` **0** |
| defaults | `chMax` -4 | `chLimit` -4, `manualSetpoint` -4 |

### 4.7 Other requests that change settings

| Request | Rule [E *other_requests*] |
|---|---|
| `/save-max-mod-level` | `maxRelModLevel` 0 to 100 and `loopMaxRelModLevel` bool, **both** needed; else error 500 and no change |
| `/save-member-id` | `memberId` 0 to 255 needed; else error 500 |
| `/save-sensor-config` | `mode` = `BuiltIn`, `MQTT`, `Bluetooth` or `External`, exact spelling; other values: 200 and no change. Ours: 400, also without `mode` (B157). With `Bluetooth` the address `selectedDevice` is stored; if it is missing the text `null` is stored (3a-6). Ours: 400 if it is not a complete address in lower case |
| `/save-schedule` | `tz_id` and `tz` only together; `skd_en` bool; `skd` any JSON value, stored as text without any check. A text is stored as it is; an object, array, number or flag is written anew: double quotes, no blanks, 21.50 becomes 21.5, escapes resolved, the last of two equal names [E `03-json-forms.json`]. Ours: what is no JSON object (or a text that holds one) gets 400 and changes nothing (B123). `skd_en`, `tz_id`, `tz` that are not taken: 400 with their names (B157) |
| `/upload-config` | section 4.9 |
| WebSocket, MQTT | mode, setpoints: 03c, 03d |
| `chMode` | from every channel only `off heat manual cool`, exact spelling; `dhwMode` only `off water` |

### 4.8 Serial console

Commands that change settings: `prefs show`, `prefs set <key> <value>`, `prefs reset`, and short forms for mode, CH setpoint, limit and min, MQTT access, room filter and sleep [C 4202967c, 42028010 to 420289f4]. Passwords, `sleep` and values with blanks were run [E]: 05a, section 10; the rest was only read.
`prefs set webAuthEn false` is the documented way back after a lost password [W]. Our firmware needs this command, or another way in without the password.

### 4.9 Backup, restore, factory reset

- **Backup** `GET /download-config`: one JSON object with all 100 storage keys in fixed order, storage values (offsets as the raw u8). It contains the MQTT password, the cloud token and the password hash in clear [E].
- **Restore** `POST /upload-config`: any subset of these keys. The JSON type must fit: bool for bool, whole number 0 to 255 for u8, whole number for i32, any number for float, text for str. Wrong types, `null` and unknown keys are ignored.
  **Values are not checked**: `chMin` 500, state period 0, `chMode` "nonsense" are taken [E]. The answer is 200 "OK". No restart.
- `roomTempFilter`: only the console commands `rtfilter` and `roomtemp filter` check 0 < factor <= 1 [E, C 0x42013958]; restore, storage and `prefs set` take any value [E]. Ours: B85.
- Outside source 3 (DIYLESS service): the original keeps it on every way in, and any other value 0 to 255 too [E]. Ours keeps the 3 as well, at every start and on every way
  in (restore, `/save-config`, MQTT `config`, console), but never asks that server: the boiler's value counts, if there is one (01, 8.4; `design-decisions.md`, no. 65). Above 6: no. 59.
- **Factory reset** `POST /reset-config`: every setting gets its default, also learned values and the web password; written after 5 s [E *left_after_reset* is empty]. The hold and Wi-Fi are not reset. With no free place in `nvs` nothing is written, and the old settings are back after a restart [E]; ours erases the entries then (B191). Ours, while the storage could not be opened: erases the whole partition `nvs` and restarts (B144; 05e, 3.1).
- For compatibility our firmware must read and write this file format, because users have such backups.
- Ours at the first start with which nobody has heated yet, and after a reset: `pidKp` 20, `pidKi` 0.005 and our `pidFloor` 25 are stored (`../docs/design-decisions.md`, no. 89). A restored file with Kp and Ki but without `pidFloor` sets the floor to 0.

## 5. Timing

| What | Time |
|---|---|
| save after the first unsaved change | 5000 ms |
| restart after `/restart` | 700 ms |
| reaction of the control values | next main loop pass (1 to 20 ms) |
| learned values into the settings | every 3 600 000 ms |

## 6. Constants

Defaults are in 4.4. Limits are in 4.5. The page's help texts give other defaults for the display (200, 10, 30, 0) than the firmware (255, 150, 30, 60) [W, E]: the firmware decides.

## 7. Test vectors

`specs/vectors/03-settings.json`, from `tools/re/gen_vectors_03.py`:

| List | Content |
|---|---|
| *items* | key, type, NVS type, default; order of the backup |
| *save_config_fields* | every field with 21 probe values: stored as, ignored |
| *save_config_limits*, *sensor_offset_steps* | edges |
| *save_config_effects*, *other_requests* | request, state before, all changes |
| *storage_load*, *storage_write* | flash contents to values and back, migrations |
| *save_times_ms*, *long_schedule*, *left_after_reset*, *export_* | saving, size limit, reset, backup |

## 8. Defects in the original

Verdicts as in `docs/decisions/0003`. "Ours" is decided; reasons for matters of judgement: `docs/design-decisions.md`.

| No. | What | Verdict | Ours |
|---|---|---|---|
| 3a-1 | `chMax` 0 means "no limit" but sets the manual setpoint to 0. The page sends `chMax` together with `chMin`, so **editing CH min while CH max is 0 (the default) sets the manual setpoint to 0**. Mode manual then asks for less than 10 °C: no heat. Fits K23 (manual mode with setpoint 10) | mechanism **Proven** on 3.0.0. That it caused the reports is **not** proven; several are from 2.x | limit only if `chMax` is a real limit, that is above 10 (spec 01, H18) |
| 3a-2 | K23, other idea in the reports: a failed room sensor blocks manual mode | **Refuted**: manual is decided before the sensor state [C 4202c34c] | copy |
| 3a-3 | `manualSetpoint` follows the CH min that was sent, not the one stored (table in 4.6) | Proven | use the stored value |
| 3a-4 | `/restart`, and every other restart, within 5 s of a change loses it | **Proven** for the request: it does not save, and the restart is due after 0.7 s (*restart_request_with_unsaved_change*). The restart itself comes before the save in the main loop [C 4200f098] | every restart that is asked for saves first, if something is waiting to be saved |
| 3a-5 | Backup with `webAuthEn` true but without hash locks everybody out: every request 401, login impossible | Proven (`03-http.json`, *sessions*) | without a hash the login counts as off, wherever the setting came from. A hash that is not 96 hexadecimal digits (upper or lower case) counts as none: in the original a cut or longer one locks out as well [E]. Restore as in the original: a file without `webAuthHash` leaves the stored one, a file with an empty one clears it. If the login is on afterwards but there is no hash, the answer (still 200) says that the page is not protected until a password is set |
| 3a-6 | Bluetooth without an address stores the text `null` | Proven | no address in the request: the stored one is used. None stored either: 400, nothing changes, not even the source. By MQTT the same without an answer (03d, 3d-4) |
| 3a-7 | Restore takes values the firmware cannot use: unknown mode, state period 0 | Proven that they are stored; their effect was not run | what the next start would not use is skipped (`design-decisions.md`, no. 59), the rest is taken, also outside the limits of the page; the answer names the skipped ones |
| 3a-8 | A schedule of 4000 characters or more is accepted and used, but lost at the next restart | Proven | refuse 4000 characters or more with an error, keep the old schedule. A blob would not be readable after going back to the original |
| 3a-9 | `mqttTimeout` has no effect | Explained: no code reads the value [C, search over all accesses to the settings object] | use it as the connection time-out, but only values above 1000 ms; otherwise the 10 s that 3.0.0 really uses. The default 200 ms stands in every unit and would cut off slow brokers |
| 3a-10 | K42, settings stop being saved until restart. Cause: a change right after a save (4.2), for example the ring turned for more than 5 s. A failed write is not the cause | **Proven** | as 4.2 (B154) |

CH min, CH max and the curve: **copy** what is accepted for compatible values, no extra limits (decision 0008).

## 9. Differences between versions

- `floorModeTemp`, `floorModeHi`, `floorModeLo` are from an older version (which one: unknown).
- A backup of 3.0.0 has 100 keys (V20). Other versions were not compared.

## 10. Open questions

1. [?] What the firmware does with a stored `chMode` that it does not know. The code compares with the four names, so it should act like off with none of them matching. Not run.
2. The serial console was mostly read, not run (4.8); the list there may be incomplete.
3. Meaning of `OtaMark`: belongs to spec 05.
4. Whether NVS runs full on real units: the emulator has no flash limits.
