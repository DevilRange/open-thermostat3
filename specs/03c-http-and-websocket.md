# 03c HTTP and WebSocket

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator, `specs/vectors/03-http.json` (list names in *italics*); [C] = machine code; [W] = the original's web pages (V27).
Settings and their rules: 03a. Hold and schedule: 03b. K numbers: `docs/research/known-bugs.md`.

## 1. Purpose

One web server on port 80 serves the pages, a JSON API for them, and `/api/set` for other programs. Users have scripts that use `/api/set`, `/save-config`, `/hold`, `/system-status` and others, so URLs, field names,
types and answers are kept. The pages themselves are vendor property: we write our own.

## 2. Inputs and outputs

In: requests, WebSocket messages. Out: settings (03a), hold (03b), received room temperature (03d, 4.6), PID integral, actions for Hybrid (04), update (05), restart; answers and status messages.

## 3. State

| State | Kept | Ends |
|---|---|---|
| up to 6 login sessions: random 32 hex digits, time of login, time of last use | RAM only | unused for 7 days, 30 days after login, logout, new password, restart, or pushed out as the oldest by a 7th login [E *sessions*] |
| failed logins in a row, locked until | RAM only | correct login |
| restart due time | RAM | - |
| WebSocket clients | RAM | connection closed |

## 4. Behaviour

### 4.1 General

- HTTP only. Up to 72 routes, handler stack 6144 bytes, the oldest connection is closed when a new one needs the place [C].
- JSON answers: `application/json`, printed over several lines with CRLF. A number that is not known (NaN) is `null` [E].
- All data routes send `Access-Control-Allow-Origin: https://diyless.com`. That is for the vendor's site. Ours: not sent. It belongs to the vendor's online functions, which are left out (decision 0008).
- CSS and JS files are sent gzipped, with `Cache-Control: max-age=604800, immutable` [E].

Every POST with JSON [E *requests*]:

| Condition | Answer |
|---|---|
| body empty or longer than 16 384 bytes | 400 `Invalid request body size` |
| body not complete in time | 408 [C] |
| `/restart`, `/reset-wifi`, `/reset-config` without `Content-Type: application/json` (case does not matter, parameters allowed) | 415. A protection against forms on other web sites. All other routes do **not** check the type |
| handler refuses | **500** with a text, on every route. The handlers do store 400 (for example `/algo-action` at 0x42031c20), but the common wrapper never reads it and passes the constant 0, which means 500, to the error function [C 0x4203329b, E] |
| success | 200, text `OK` unless the table says otherwise |

**Broken JSON is not an error**: what was read before the break is used. `{"chMin":35` without the closing brace sets CH min [E]. See 3c-2.

What the reader takes besides strict JSON [E `03-json-forms.json`], in every POST and in the MQTT command `config`. Ours takes all of it too:

- Texts and names in single or double quotes. The closing quote must be of the same kind; the other kind may stand inside. Both know the same escapes: `\" \' \\ \/ \b \f \n \r \t \uXXXX`.
- Names without quotes, of `0-9 A-Z a-z _` and the backtick, also with a digit first. Any other character ends the name; if then no colon follows (blanks allowed), the reading ends there. An empty name needs quotes. Values that are texts always need quotes.
- Numbers with `+`, and without digits before or after the point.
- What follows the complete object is ignored.
- A name that comes twice: only the last value counts, also if its type is wrong; then the field is ignored.
- Half a surrogate pair is no error: a first half is dropped, a second half without a first one becomes a character of four bytes (`\ude00` gives f0 90 88 80). `\u0000` stays in the text in memory; only the part before it is saved [C for the saving].

The reading ends, and in the original what came before counts, at: an unknown or incomplete escape, a comment, `True`, `False`, `None`, `NaN`, letters directly after a number, `true`, `false` or `null`
(that value still counts), a comma without a following member or item, an 11th level of nesting (the outer object is the first), a UTF-8 mark at the start. Ours (3c-2, design decision 32): each of these is broken JSON, except: one comma directly before `}` or `]`; `True`, `False`, `None` as `true`, `false`, `null`; and, only in `/api/set`, `/pid-ierr`, `/save-config` and MQTT `config` and only directly in the outer object,
`unavailable`, `unknown`, `none`, `nan` (any case) or an empty value, which count as `null`. `null` always means "not given", never 0.

### 4.2 Pages and files (GET)

`/ /heating /config /dhw /fwupdate /schedule /sensor /connect /system /algo /login`; `/css/tokens.css /css/device.css /favicon.ico /img/favicon.png`;
`/js/` with `icons diyless-dial diyless-kit app forms schedule curve-editor tz-data` + `.js`. Only the page addresses are worth keeping, for bookmarks. `POST /config`, which old vendor articles describe (V13), does not exist in 3.0.0 [E *routes*].

### 4.3 Data (GET, JSON)

Types of all fields: *json_types*.

| URL | Content |
|---|---|
| `/config-state` | settings under their API names (03a 4.4, exceptions in 4.5), plus `pidIntegral` (now), `mqttOutsideSensorTopic` |
| `/schedule-state` | `enabled` **0 or 1**, `tz_id`, `schedule` (JSON as text) |
| `/sensor-config-state` | `sensorMode` (name, 03a 4.7), `bleAddr`, `mqttSensorTopic` |
| `/last-scan-results` | `scanning`, `empty`, `devices` (missing if none): `Address`, `Temperature` °C, `Humid` %, `BatteryLevel` %, `BatteryMv`, `Rssi` dBm |
| `/burner-protection` | **ours** (F05): `now` (as `burnerProtectionNow` in `/system-status`), `day`, `events`; `{}` while it is off (`docs/features/F05-burner-protection.md`, "Web page") |
| `/config-thermostat-state` | table below |
| `/system-status`, `/system-data` | table below; the second has the settings `chMax chMin heatOnSensorFailure sensorFailureSp memberId maxRelModLevel loopMaxRelModLevel` and `pidIntegral` in addition |
| `/algo-state` | state of Hybrid (names and units: spec 04) followed by the Hybrid settings and `heatingAlgorithm optStart maxPreheatMin legionellaEn legionellaDay` |
| `/wifi-state` | `ssid rssi ip host apSsid setupMode connected` [C, not run] |
| `/download-config` | backup, 03a 4.9 |
| `/ota-progress` | **text**, `idle:` when nothing runs; else see spec 05 |
| `/ota-state` (ours) | versions, trial and result of the last update, with what is missing since (`last.lost`): docs/features/F08-update-from-file.md, section 9, as all requests of the update from a file |
| `/auth/status` | cloud login state: `enabled connected tokenRejected account` |

3.0.0 does not send `chTemp`, `chTarget` and `outsideTemp` in `/system-status`, only in `/config-thermostat-state` [E]. Ours adds the three there, same meaning, for B44 and B45, and `curveOutsideTemp`, `curveOutsideState` (3c-9), same names and values as in `/config-thermostat-state`, whatever the algorithm is; the page shows them only for the heating curve.
Ours also sends there the point of the schedule that the control waits for (B176), always both: `nextPointTime`, local time in the house in the form of `time` ("2027-01-04 06:30:00", so that a change of summer time in between does not matter), and `nextPointSetpoint`, °C, within the room limits. While the schedule searches, what the search would find. Both `null`: schedule off, no usable entry, or the clock not set.

`/config-thermostat-state` [E, C]:

| Field | Meaning |
|---|---|
| `chTarget` | water setpoint now sent, °C |
| `chTemp` | flow temperature, °C |
| `outsideTemp` | outside temperature from the **selected** source, °C or `null` |
| `outsideOtTemp` | from the boiler (message 27) |
| `onewireTemp`, `onewireLastSeen` (s), `onewireConnected`, `onewireWarning` | wired sensor |
| `mqttOutTemp`, `mqttOutLastSeen`, `mqttOutConnected` | received by MQTT; only filled while this source is selected |
| `diylessOut`, `weatherapi`, `openWeatherMap` + `Enabled Connected Temp TempFeelsLike LastSeen` | weather services |
| `pidFloorInUse` (ours) | lower bound of the PID after CH max and the limit of the boiler, °C; 0 = no floor works; whatever the algorithm is (F10, rule 1) |

`/system-status` [E, C]:

| Field | Meaning, unit |
|---|---|
| `fwVersion` | version |
| `memFreeTotal memFreeLargest memFreeSmallest` | internal memory in KiB, rounded down: free, largest free block, lowest free since start. `memFrag`: text `"39%"` = 100 - 100 x largest / free, from the bytes [C 4202ff3c: heap information of memory type 0x804, each value shifted right by 10] |
| `boilerUpper`, `boilerMax` | limits reported by the boiler (messages 49 and 57), °C, 0 = not known. **Ours:** both are `null` until the boiler has told them, like every other value that it has never sent (`design-decisions.md` no. 83) |
| `relModLevel`, `flameOn` | burner % and flame |
| `nvsStatus` | `OK`, `FAILED` |
| `restartReason` (ours) | text, at most 199 characters, any characters: why it started, for example `Crash: assert failed: ...`, `Watchdog: task main at 0x42012345`, `Watchdog: reset reason 16` (the ROM's number: 9 the guard of a wanted restart, 16 light sleep or the boot loader), `Supply voltage too low`; missing after any other start |
| `reducedStart`, `reducedMin` (ours) | `true` and the whole minutes left, only in a start without Bluetooth, MQTT and weather after repeated crashes (design-decisions.md, 68); missing in every other answer |
| `otStatus` | `OK`, `Fault`, `No connection`. "No connection": no answer yet, or the last one is more than 1149 ms old (spec 02, 4.12); not the "lost" of 60 s |
| `sensorType`, `sensorState` | name; `OK`, `WARNING`, `Waiting...`, `FAILED`. Original: a pushed value never gave `WARNING` in our runs, also not after a dropped jump or a refused text [E]. Ours: `WARNING` while the value is still valid, but an `/api/set` was refused and no room value has been accepted since |
| `sensorLastSeen` | s since the last value of the chosen source; 0 while there was none (B94). What the original shows for a value older than 24.8 days was not run [?]. Ours: right up to 24 days, then it stays there |
| `bleSensorRssi`, `bleSensorBatt`, `bleSensorLoss` | dBm; text `"2820mV; 77%"`; text `"--"` or `"3% (62 / 2)"`: whole percent, received / lost (05b, 7.4). Ours, for a thermometer that tells only one of the two (F12): `"2820mV"` or `"77%"` |
| `SensorInt` | **ours** (F04): °C of the built-in sensor while another sensor is chosen, with its offset (`intSensorOffset`; without it while the wired sensor is chosen, because the setting is the offset of that one then); missing while it is the source itself or has had no good value for 120 s. The original tells it in MQTT only (03d) |
| `chipProgram`, `chipBoard`, `chipCpu`, `chipUptimeRaw` | **ours** (F15): the last answer of the STM32 to the status request (02, 4.2); `null` without an answer. The last one is its running time at that moment as it told it; the unit is not known [?] |
| `chipSilent`, `chipRestarts`, `chipRestartedAgo` | **ours** (F13): `true` while the STM32 does not answer; how often it was restarted for that since our start; seconds since the last time, `null` without one |
| `thermometerRepeats` | **ours** (F12): `true` while the chosen thermometer counts as failed because it only repeats its last packet, otherwise missing |
| `burnerProtectionNow` | **ours** (F05): what the burner protection does now, only while it is on; the members are in `docs/features/F05-burner-protection.md`, "Web page" |
| `wifiRssi` | signal of the Wi-Fi network in dBm, only while connected; also in `/system-data` [C 0x42030305, E with a simulated access point] |
| `uiError` | text as `c_error` in 4.7 |
| `time`, `uptime` | text `HH:MM:SS`, `--:--:--` if not known; s |
| `pidIntegralCurrent` | integral of the PID |
| `memberIdBoiler`, `chWaterPressure` (bar), `dhw2Temperature`, `exhaustTemperature` (°C) | from the boiler. **Ours** (F02): with the setting `exhaustOther` the last one is right in both number formats, `null` = no value. `exhaustNeedsSwitch` (only sent as `true`): the setting is off, and the last two numbers were from 501 to 32,000 (`design-decisions.md` no. 87) |
| `outsideTemperature` | message 27 + sensor offset, **whatever source is selected** (3c-5) |
| `faultCode`, `faultFlags` | number; text (spec 02) |
| `remoteOverride`, `remoteOverrideFn` | messages 9 and 100 |
| `otErrStats` | text, four percentages: parity, invalid, timeout, other |

### 4.4 Actions (POST)

| URL | Fields | Effect, answer |
|---|---|---|
| `/save-config` | 03a 4.5 | always 200. Ours: 400 if a field was left out (decision 53) |
| `/save-sensor-config`, `/save-schedule`, `/save-member-id`, `/save-max-mod-level`, `/upload-config`, `/reset-config` | 03a 4.7, 4.9 | |
| `/api/set` | `roomTemp`, `outsideTemp`, `ierr` | 4.5 |
| `/pid-ierr` | `ierr` | 4.5 |
| `/hold` | `mode` = `boost away vacation off`; `temp` °C number; `minutes` whole number, 0 or missing = default | 03b. Other mode: 500 `invalid mode`. Minutes as text or negative count as missing. Ours: decision 54 |
| `/algo-action` | `action` = `calibrate cancel reset legionella` | spec 04. Missing: 500 `Error: missing action`; other: 500 `Error: unknown action`. `legionella`: hot water 60 °C for 60 min |
| `/start-scan` | - | Bluetooth scan (05); 500 `already in scan mode` |
| `/restart` | - | 200 `Restarting`, restart after 700 ms |
| `/reset-wifi` | - | 200 `Restarting into setup mode` [C]; Wi-Fi data are erased at the next start |
| `/do-fwupdate` | `version`, optional `sessionId` | download from the vendor (05). Missing: 500 `Error: no target version to update` |
| `/fw-upload-stm` | raw file, up to 65 536 bytes | update of the STM32 (02, 05) |
| `/login`, `/logout` | 4.6 | |
| `/auth/init` (GET), `/auth/callback`, `/auth/disable` | - | vendor cloud, out of scope |

### 4.5 `/api/set` and `/pid-ierr`

Values may be a number or a text with a number; the same reading rules as MQTT (03d 4.6). Order: `ierr`, `roomTemp`, `outsideTemp`. The first bad one ends the request, but the ones before it are already used [E *api_set_and_pid_ierr*]. Ours: a bad field does not stop the others; the answer (400) names the first bad one. Outside -40..85 is bad too. A good value that is not used (another source, jump) keeps 200, and the text says so (decision 53, B157). Otherwise a failed room sensor would also take away `outsideTemp`, which has an effect in ours (3c-3). Quoted words stay an error, as in the original (500 there).

| Value | Answer |
|---|---|
| field missing, or `null`; unknown fields | 200, nothing changes |
| `""` | 500 `<field> should be float, but was empty` |
| `true`, `[]`, `"21,5"`, `"nan"`, `"inf"`, `"1e39"` | 500 `<field> is not a valid number` |
| 0, `"0x10"` (= 16) | 200, taken as a real value. **0 does not mean "no value"** |
| a temperature outside -40 to 85 °C | ours: not used |

| Field | Effect |
|---|---|
| `roomTemp` | room temperature, exactly like the MQTT topic; only used if the sensor source is MQTT. Valid for 120 s (03d 4.6) |
| `outsideTemp` | checked, answered `OK`, then **thrown away** (3c-3) |
| `ierr` | should set the PID integral, but the value sent is **not used** (3c-4) |

### 4.6 Login

Only if `webAuthEn` is on [E *login_needed*].

- Free without login: `/login /logout /favicon.ico /img/favicon.png /css/tokens.css /css/device.css /js/icons.js /js/diyless-kit.js /js/app.js /auth/callback`.
- All others need the cookie `otsess`. Exception: `/api/set` also accepts `Authorization: Bearer <password>`, with exactly this spelling of `Bearer`. No other route does.
- Refused: 302 to `/login` if the request's `Accept` contains `text/html`, else 401 `{"error":"unauthorized"}`. The original reads at most 127 characters and answers a longer `Accept` with the 401, so Chrome and Edge (145 characters) never see the login page [E `netfaults.py login`].
  Ours (B153): the whole header counts; one that is too long for the buffer is searched as far as it was read.
- `/ws` needs the cookie as well, Bearer does not count. Without it the connection is refused before the handshake; there is no 401 text [E *sessions* for the check, C 4203c574].

`POST /login` with `{"password":"..."}`, 1 to 256 bytes:

| Case | Answer |
|---|---|
| login is off | 200 `OK` |
| correct | 200, `Set-Cookie: otsess=<32 hex>; Path=/; HttpOnly; SameSite=Lax; Max-Age=2592000` |
| wrong | after 250 ms: 401 `{"error":"bad password"}` |
| locked | 429 `{"error":"locked"}`, `Retry-After` in s |

The 5th wrong password in a row starts a lock of 30 s. After it each further wrong one locks again: 60, 120, 240, 480, then always 900 s [E *sessions*]. A wrong Bearer password counts too [E].
Bearer takes passwords of up to 152 bytes; longer ones get 401 and are not counted [E].
Ours: (1) a wrong password equal to one of the last 4 different wrong ones (salted hash, RAM only, the longest unused is dropped) is refused with 401 but neither counts nor starts a lock. Counter, lock times and the answers during a lock are as in the original, shared by `/login` and Bearer.
(2) `/login` takes a body of up to 1,536 bytes, the length of the password is not checked there; Bearer takes up to 241 bytes (B111).
`/logout` clears the cookie (`Max-Age=0`) and the session.

### 4.7 WebSocket `/ws`

**To the thermostat**: text `name=value` [E *websocket_received*].

| Message | Effect |
|---|---|
| `c_mode=` `off heat manual cool` | heating mode; other words ignored |
| `c_target=<number>` | mode `manual`: `manualSetpoint`, else `roomSp`. No rounding; ours: limited as in 3c-8. Text that is not a number is ignored |
| `w_mode=` `off water` | hot water |
| `w_target=<number>` | hot water setpoint; ours: limited as in 3c-8 |

Every message is also sent back unchanged to its sender [C]. Our page should not rely on that.

**From the thermostat**: a JSON object to all clients, every 5000 ms, and 10 ms after a settings change or a new client [C]. Samples: *websocket_sent*.

| Field | Type | Content |
|---|---|---|
| `c_current`, `c_target` | text, 1 decimal | room temperature and setpoint; in mode `manual` flow temperature and `manualSetpoint`. Ours: `c_current` is `nan` without a room temperature, and after DATA-INVALID for the flow, where the original sends `0.0` (B80) |
| `c_mode`, `c_action` | text | mode; action `off idle heating cooling`, or empty while the boiler does not answer |
| `c_error` | text | first that applies: `OT conn loss`, `Boiler error <code> (<flags>)`, `Boiler service`, `Sensor error`, `MQTT error: ...`; else empty |
| `c_step` | text, 2 decimals | `RoomSpStep` |
| `c_cool_avail` | bool | boiler can cool |
| `c_min`, `c_max` | number | `heat`: `roomSpMin`, `roomSpMax`. `manual`: max(10, CH min) and the lowest known of CH max, `boilerMax`, `boilerUpper`, at most 80; 80 if none is known. A CH max of 10 or less counts as none |
| `w_current`, `w_target`, `w_mode`, `w_action` | text | hot water. Ours: `w_current` is `nan` after DATA-INVALID, where the original sends `0.0` (B80) |
| `w_min`, `w_max` | number | **ours**, as 3.0.1.alpha (B146): max(30, `dhw_lower`) and min(80, `dhw_upper`) once a range of ID 48 has counted (02, D7), else 30 and 80 |
| `holdMode` | text | `off boost away vacation` |
| `holdSetpoint`, `holdUntil` | number | only during a hold; Unix time in s, 0 = no end |
| `holdLeft` | number | **ours** (B37): whole seconds until the hold ends. Only while a hold with a duration runs and the clock is not valid, so that `holdUntil` is 0 although the hold ends by itself; with a valid clock, or for a hold without an end, it is missing |

## 5. Timing

Status message 5000 ms, 10 ms after a change. Restart 700 ms after the request. Wrong password 250 ms. Sessions: 7 and 30 days. Lock: 30 to 900 s.

## 6. Constants

Body 16 384 bytes, login body 256, STM32 file 65 536. 6 sessions. Password hash: 03a, `webAuthHash`.

## 7. Test vectors

`specs/vectors/03-json-forms.json` (made during the review of the settings core): *json_forms*, *json_forms_mqtt_config*, *web_password_bytes* (which bytes of a password are hashed), *name_without_quotes*.
`specs/vectors/03-http.json`, from `tools/re/gen_vectors_03b.py`: *routes*, *json_types*, *requests*, *api_set_and_pid_ierr*, *ierr_value_is_not_used*, *save_config_pidIntegral*, *login_needed*, *sessions*, *websocket_received*, *websocket_sent*.

## 8. Defects in the original

| No. | What | Verdict | Ours |
|---|---|---|---|
| 3c-1 | errors of the request are answered with 500 | **Proven** | keep the texts; use 400 |
| 3c-2 | cut or broken JSON is applied as far as it was read | **Proven** | read all of it first; if it is not complete JSON: 400 `The body is not complete JSON (byte 17); nothing was changed`, change nothing. MQTT `config` and `schedule`: nothing changes, one log line as the original writes for `schedule`. Words for a missing value: 4.1. A log line for every refused body |
| 3c-3 | `outsideTemp` in `/api/set` is ignored, although the page names the source "MQTT/REST" and the answer is OK | **Proven** (value sent, not stored; the receiving function is empty [C 42121780]) | hand it to the same function as the MQTT value, under the same condition (source 2 selected) |
| 3c-4 | `ierr` in `/api/set` and `/pid-ierr`: the PID integral is set to the content of an unset variable, not to the value sent. Between -15 and 15 that content changes the trim of Hybrid | **Proven** (*ierr_value_is_not_used*: with three contents, always that content, never the value [C 420321c0, 4202d14c]). What stands there on a real chip is unknown. `pidIntegral` in `/save-config` works | use the value; where it goes and which values are accepted: spec 01, H14 |
| 3c-5 | K86: the tile "Outside" shows 0 °C. The page takes `outsideTemperature`, which is message 27, not the selected source | **Explained**: field [C, E], page [W] | our page uses `outsideTemp` of `/config-thermostat-state`; keep the field for others |
| 3c-6 | K85: the tile "Flow" and the setpoint row show the boiler's upper limit. The page takes `boilerUpper`; the API has the right value in `chTarget` | **Explained**: page [W], fields [C, E] | page only |
| 3c-7 | K90: code 255 is shown as a fault. The page marks every code that is not 0, without looking at the fault flag | **Explained**: page [W] | show a fault only with the fault flag |
| 3c-8 | Range of `c_target`, `w_target` | **Proven** | limit to the announced range: `c_target` to `c_min`..`c_max`, `w_target` to `w_min`..`w_max`. A value that is not a number is ignored. The same for MQTT (03d) |
| 3c-9 | With the heating curve and an outside source that is not connected, the heating page says that heating stays off until the source is back. True for the boiler's sensor. With every other source heating goes on with the last value or with 0.0 | **Proven** for the control (`03-pushed-values.json`, *expiry*), page [W] | boiler's sensor without a value since the start: the same message. All other cases (spec 01, 8.4): the message says that heating goes on and with which value: the last one, or 0 °C; with the boiler's sensor also that a restart ends it; other sources before the first value: that it waits for it. For this `/config-thermostat-state` gets two more fields: `curveOutsideTemp` (°C or `null`) and `curveOutsideState` = `live last assumed none` |
| - | K72 for REST | see 3c-3; for MQTT 03d | |
| - | K47: page slow while the vendor's server is down | **Unproven**: network waiting cannot be run in the emulator | copy; our firmware has no such connection |

## 9. Differences between versions

Login, `/hold`, `/algo-*` and `/api/set` with Bearer are new in 3.0.0 or 2.3 (V04, V12, V27). None of the vendor's open projects uses these URLs or message formats; only the path `/ws` is shared.

## 10. Open questions

1. `/wifi-state`, `/auth/init`, 408 and the network side of the WebSocket were read, not run.
2. The setup page of the access point uses its own routes `/api/scan /api/configure /api/status /api/done` [W]; not analysed here, spec 05.
