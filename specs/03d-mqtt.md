# 03d MQTT and Home Assistant

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator, `specs/vectors/03-mqtt.json` and `03-pushed-values.json` (list names in *italics*); [C] = machine code; [W] = web pages (V27) or public vendor text.
Settings: 03a. Hold and schedule: 03b. K numbers: `docs/research/known-bugs.md`.

## 1. Purpose

Connection to the user's own MQTT broker: publishes state, takes commands, announces all entities to Home Assistant (HA). **Topics, field names, unique IDs and device ID must stay exactly the same**, otherwise users
lose their HA entities, history and automations.

The vendor's cloud uses a second, separate MQTT client: by default `wss://broker.diyless.com:443/mqtt` with a token from the vendor's login, or a broker of the user's choice (`remoteBrkUri` ...), and it also sends telemetry
if `telemetryEn` is on. This is **out of scope**. Only its settings keys are kept (03a).

## 2. Inputs and outputs

In: settings, all values of control, OpenTherm and sensors, commands from the broker. Out: messages; settings; received room and outside temperature; display on, dim, off.

## 3. State

- Connected or not; number of refused logins in a row; time of the next try.
- "Announce again" flag; time of the next state and of the next availability message; last sent `scheduleEnabled`; first message since start sent or not.
- Per received temperature (room, outside): value, time of the last accepted value, "one value was skipped" flag. In RAM only.

## 4. Behaviour

### 4.1 Connection

| | |
|---|---|
| Address | `mqtt://` or `mqtts://` + `mqttIp` + `:` + `mqttPort` [C 4201a49c]. Empty `mqttIp`: MQTT off |
| Client ID | MAC address with colons |
| User, password | from the settings, blanks at both ends removed; empty = none |
| TLS | certificate and host name are checked against the built-in list of public authorities [C]. A self-signed certificate is refused |
| Keepalive 20 s, network time limit 10 s, new try after 10 s, buffers 2048 bytes, no last will | [C 42019ccc] |
| Login refused | pause of 30 s × 2^(n-1), n = refusals in a row, at most 6 (960 s) [C 4201a5fc] |
| Changed address, port, TLS, user or password | new connection at once, no restart [C 4201a49c] |

Subscriptions, QoS 0, at every connection: `~/cmnd/#` and `diyless_thermostat_<ID>/iterm`, the second always with the ID [E]. The vector *subscriptions* lists only the first, because it was recorded without the part that keeps the integral.
Incoming messages of more than 16 384 bytes are dropped [C].

Names used below:

- `<ID>` = MAC address, 12 upper-case hex digits, no colons.
- `~` = `diyless_thermostat_<ID>` if `mqttIdTopics` is on, else `diyless_thermostat`.

### 4.2 Topics sent

All with QoS 0 [E *first_state_messages*, *discovery*, *messages_over_time*].

| Topic | Retained | Content | When |
|---|---|---|---|
| `~/stat/things/thermostat/properties` | no | state, 4.3 | every `HaStatePeriod` s (5). Left out if the text is the same as the last one, no setting changed and less than 30 s have passed. As `uptime` is in the text, this only shows with `HaStatePeriod` 0: about once a second, not with every pass [E *messages_in_10_s*] |
| `~/avail` | no | availability, 4.4 | every 2 × `HaStatePeriod` s (0: with every pass), and with the next pass when one of its values changes |
| `~/stat/things/thermostat/properties/schedule` | no | `{"skd_en":false,"skd":{...}}` | after the start and when `scheduleEn` changes; **not** when only the schedule text changes |
| `homeassistant/.../config` | yes | discovery, 4.7 | see below |
| `~/otlog` | no [C] | OpenTherm log, 4.5 | with the state message, if there are entries |
| `diyless_thermostat_<ID>/iterm` | yes [C] | PID integral, 4.8; always with ID | when it changed by more than 0.1 |

The MQTT task runs every 250 ms. Discovery, state and availability are sent at once, in this order:

1. at the first connection after a start,
2. after **every** settings change, also of the setpoint: 74 discovery messages each time [E],
3. after a change of `mqttIdTopics`, under the new topics. The same pass that sees the change breaks the connection (0x42019a34); the library connects again after 10 s and the new command topics are subscribed. The announcements usually go out before the break; if not, after the new connection [E *subscriptions*]. Two commands do **not** move with it, see 4.6 and 3d-11.

After a lost connection they are not announced again; the retained messages are still at the broker [C: nothing sets the flag]. A broker that lost its data gets the discovery at the next settings change or restart.

### 4.3 State message

One JSON object, keys in this order [E *first_state_messages*, *state_differences*].

| Key | Type, unit | Content |
|---|---|---|
| `idx` | text | `diyless_<ID>` |
| `temperature`, `temperatureRaw` | °C | value of the chosen sensor (`room_raw` of spec 01); the same **after** the filter of 120 s (`room_filtered`), in spite of the name. Both `null` if the sensor is not ready or has failed. `temperatureRaw` is missing if it is exactly 0, as before the first run of the filter [E *room_temperature*] |
| `targetTemperature` | °C | `roomSp` |
| `mode` | text | `heat off cool`; `off` in mode `manual` |
| `targetTemperature_manual` | °C | `manualSetpoint` |
| `mode_manual` | text | `heat` in mode `manual`, else `off` |
| `CHEnabled` | bool | mode is `heat` (false in `manual`) |
| `action`, `action_manual`, `DHWAction` | text | `off idle heating cooling`, see below; the first two are always equal |
| `CHState` | bool | boiler is heating (its CH bit, also without a flame) |
| `CHTemperature`, `CHPressure`, `CHRetTemp` | °C, bar, °C | from the boiler |
| `DHWState` | bool | hot water runs |
| `temperature_manual` | **text**, 1 decimal | flow temperature again |
| `DHWTemperature`, `DHW2Temperature`, `OtOutsideTemp`, `ExhaustTemp` | °C | from the boiler. `OtOutsideTemp` includes the sensor offset. **Ours** (F02): with the setting `exhaustOther` the exhaust temperature is right in both number formats, `null` = no value |
| `FlameState`, `FlameLevel` | bool, % | |
| `FaultState`, `FaultCode`, `FaultFlags`, `DiagnosticState` | bool, number, text, bool | `FaultFlags`: names of the bits 0, 2, 3, 4 and 5 of message 5, joined with comma and blank; bit 1 is left out, no fault = empty text [E *fault_flags*] |
| `OutsideTemp` | °C | from the selected source, `null` if none |
| `CHSetpoint` | °C | water setpoint now sent |
| `chMin`, `chMax` | °C | settings |
| `chBoilerUpper`, `chBoilerMax` | °C | limits reported by the boiler, as numbers of 8 bits with sign: 200 is sent as -56 [E *whole_numbers*]. **Ours:** both and every measured value are `null` until the boiler has sent them (`design-decisions.md` no. 83) |
| `DHWMode`, `DHWEnabled`, `DHWSetpoint` | text `heat off`, bool, °C | settings |
| `IntegralTerm` | number | PID integral; empty text while the retained value is awaited |
| `IntegralTermRestored`, `SensorReady`, `SensorError`, `OTConnLoss`, `OTConnState` | bool | `OTConnState` is the opposite of `OTConnLoss` |
| `BoardReset` | `true` | **only in the first message after a start** |
| `SensorExt`, `SensorInt` | °C | wired and built-in sensor; missing if there is none |
| `bleBatt bleBattLevel bleHumidity bleTemp blePacketLossRatio bleRssi bleLastSeen` | mV, %, %, °C, %, dBm, s | all `null` if the sensor is not chosen, or is chosen and has no current value [E *sources*]. `blePacketLossRatio`: whole number, fraction cut [C] |
| `mqttSen`, `intSen`, `stmExtSen`, `mqttOutSen`, `diylessOutSen`, `openWeatherMapOutSen`, `weatherApiOutSen`, each + `State ConnState Temp LastSeen` | bool, bool, °C, s | `State`: source selected. The others are `null` if it is not selected, **and also if it is selected and has no current value**: `ConnState` is `true` or `null`, never `false` [E *sources*]. No `intSenLastSeen` |
| `dispOnLvl dispDimLvl dispCurrLvl`, `dispLit dispDim`, `ambLight` | number, bool, number | display; `ambLight` is a whole number, 0..65535 |
| `uptime` | s | |
| `WiFiRssi` | dBm | missing without Wi-Fi |
| `scheduleEnabled` | bool | |

**Action** [E *action*]; the page's `c_action` (03c 4.7) is the same text:

| Mode | `action` and `action_manual` |
|---|---|
| `off` | `off` |
| `heat`, `manual` | `heating` if the boiler tells CH active **and** flame, else `idle`. CH active without a flame is `idle`; the boiler's cooling bit does not count |
| `cool` | `cooling` if the boiler tells cooling active or we ask for cooling (bit 2 of message 0), else `idle` |

`DHWAction`: `off` if hot water is off, `heating` if the boiler tells DHW active, else `idle`; no flame needed.

**Numbers** have so many decimals that there are **7 digits** together with those before the point (a single 0 counts too): 6 decimals below 10, 5 below 100 and so on; rounded, zeros at the end left out [E *number_texts*]:
20.38 (not 20.3799992), 41.99609, 0.003906, 123456.8. From 1e7 and up to 1e-5 with an exponent: `1e7`, `1e-5`. Not a number and infinite: `null`. `temperature_manual` has one decimal: `"42.0"`, and `"-0.1"` for -0.05.
The numbers of the schedule message are the stored text, unchanged.

If the boiler has not answered for 60 s, all values from the boiler, from `CHState` to `DiagnosticState` without `CHSetpoint`, become **empty texts** `""` [E]; so does the action, except when it is `off`.

### 4.4 Availability

`online` or `offline` per key [E, C 4201b7b0]:

| Key | online if |
|---|---|
| `climate` | always |
| `ot` | boiler answered within 60 s |
| `bleSensor`, `mqttSensor`, `internalSensor`, `stm32ExtSensor`, `diylessOutTempSensor`, `WeatherApiOutTempSensor`, `openWeatherMapOutTempSensor` | the sensor has a current value, **selected or not**: the built-in and the wired sensor as long as they are read, a pushed room value until 120 s after the last one, also when another source was chosen meanwhile [E *sources*]. `mqttSensor` stands **only for the room value**, although the outside entities use it too (3d-12) [E *availability*] |
| `screenDim`, `screenOff` | `DispDimTout` is not 0, `DispOffTout` is not 0 [E] |

There is no last will. When the thermostat is gone, HA notices only through `expire_after` of the sensors; the climate entities stay available with old values (3d-2).

### 4.5 OpenTherm log

Collected entries go out with each state message [C 4201c324]. Formats by `OtMqttOut` [E *log_formats*]:

| Value | Message |
|---|---|
| 0, 5 and more | none. With 0 nothing is collected, with 5 and more the words are. What was collected and not sent, at most 50 entries, stays and goes out first when a log is switched on again [C 0x42020f88, 0x420215d0] |
| 1 | lines `T190000` |
| 2 | JSON array of such texts |
| 3 | lines `50003 T190000` (3d-10) |
| 4 | JSON array of `{"timestamp":50003,"command":"T190000"}` |

`T` = sent by the thermostat, `B` = from the boiler, then the word in lower-case hex **without leading zeros**, at least 4 digits. The time is in ms since the start and strictly increasing (spec 02, 4.9).
The field `otLogStream` of the `config` command switches a stream for the vendor's tools; not stored. Only `true` and `false` count. The original applies it also when the JSON breaks behind it; ours refuses such a message as a whole (B42).

### 4.6 Commands

Topic `~/cmnd/things/thermostat/properties/<name>` [E *commands*]. Blanks at both ends are removed. A payload that does not fit is ignored without an answer.
The mark "retained" is not looked at [C 0x4201a13c]: what the broker has kept is carried out again at every login (3d-14, 3d-15).

After a change of `mqttIdTopics` two commands stay on the **old** topic, which is no longer subscribed, so they are dead [E *commands_after_a_change_of_the_topics*]: `outside_temperature` until a restart, and `schedule` until the next pass in which the schedule is running. If the
schedule was never on between the start and the change, `schedule` stays there until a restart, also after it is switched on. This includes the schedule switch in HA. All others move at once, the three buttons with the next announcement (3d-11).

| `<name>` | Payload | Effect |
|---|---|---|
| `mode` | `heat off cool manual` | heating mode |
| `mode_manual` | `heat` or `off` | mode `manual`, or mode `off` |
| `targetTemperature` | number | `roomSp`, rounded to 0.01 |
| `targetTemperature_manual` | number | `manualSetpoint`, rounded to 0.1 |
| `DHWMode` | `heat` or `water`; `off` | hot water |
| `DHWSetpoint` | number | rounded to 0.1 |
| `chmax` | number | CH max, rounded to 0.1. Without the side effect on the manual setpoint (03a 4.6) |
| `max_modulation` | number | rounded to 0.1, then the fraction is cut, then **cut to 8 bits**: 17.7 gives 17, 99.96 gives 100, -0.6 gives 0, -1 gives 255, 256 gives 0 [E *commands_texts_and_rounding*] |
| `tempSource` | `0 1 2`, or `BuiltIn MQTT Bluetooth External` | sensor source. Read as a whole number: `01` and `+1` are taken too. `3` is refused, `External` is accepted. **`2` and `Bluetooth` erase the stored sensor address** (3d-4) |
| `temperature`, `outside_temperature` | number | see below |
| `schedule` | `{"skd_en":bool,"skd":{...}}`, both optional | 03b. `skd` is an object, but **anything is stored without a check** [E *commands_texts_and_rounding*]: a text as it is (`""` empties the schedule, `"nonsense"` replaces it), a list, number or flag as JSON; only `null` changes nothing. Ours: as `/save-schedule`, what is no JSON object, or a text that holds one, changes nothing (B123). Broken JSON: ignored, log "Failed to parse json. InvalidInput" [E]. Words for a missing value: refused as a whole, as in the original |
| `config` | JSON as `/save-config` | 03a 4.5. Broken JSON: applied up to the break [E]; ours as `schedule` (B42); words for a missing value and empty values skip the key (03c 4.1) |
| `btnDisplayOn`, `btnDisplayDimOn`, `btnDisplayOff` | any (HA sends `PRESS`) | display |

**Numbers**: decimal point, `1e1` and `0x10` work; decimal comma, units, `nan`, `inf` and empty do not. The text ends at a zero byte: `20.5` with a zero byte behind it is taken, whatever follows; words (`heat`) with a zero byte are refused [E *commands_texts_and_rounding*, *received_room_values*].
Limits of the setpoints in ours: 03c, 3c-8.

**Received temperatures** (`temperature`, `outside_temperature`, and `/api/set`) [E `03-pushed-values.json`]:

| Rule | |
|---|---|
| Used only if | the source is selected: `tempSource` 1 for the room, `OutTempSrc` 2 for outside. Other sources, "Auto" too, drop the value |
| 0 | is a **real value**, not "no value" |
| outside -40 to 85 °C | ours: ignored (01, H12) |
| empty, text, `null` | ignored; the last value stays and its age goes on |
| Jump filter | if the last value is at least 1 (or at most -1) and the new one differs by more than 50 % of it, the first such value is skipped; the next one is taken, whatever it is |
| Room value expires | when the last accepted one is **older than 120 000 ms**: sensor failed (01), `temperature` = `null`, `SensorError` = true. The next value ends this at once |
| No room value yet | "waiting" for 120 s after the start or after this source was selected, then failed |
| Outside value expires | after 120 s **only for display**: `mqttOutSenConnState` (03c: `mqttOutConnected`). **Control goes on with the last value without limit** (24 h run) (3d-1) |
| No outside value since the start | control uses **0.0 °C** (3d-1) |

So a sender should send at least once a minute. The page's text "at least every 15 minutes" is wrong for 3.0.0, V13's "2 minutes" is right. Ours makes the page's text true (K73).

All other outside sources except OpenTherm are treated like the MQTT one: last value without limit, 0.0 before the first [C 4202bfd4, E for the start value]. The OpenTherm source gives "no value" if message 27 is not supported or the value, with
the offset, is not between -40 and 50 or is **exactly 0.0** [E *outside_from_opentherm*]; that belongs to spec 01 (K06).

### 4.7 Home Assistant discovery

Complete messages: *discovery*. First three empty retained messages remove the topics of old versions: `homeassistant/climate/diyless_thermostat_{dhw,manual,climate}/config`. Then, all retained:

- 3 climate entities, 1 switch, 64 sensors and binary sensors, 3 buttons.
- Topic: `homeassistant/<component>/diyless_<ID>/<object>/config`. Buttons: `homeassistant/button/diyless_<ID>_<object>/config`.
- Device, in every message: `ids` `["diyless_<ID>"]`, `name` `DIYLESS Thermostat 3`, `mf` `DIYLESS`, `mdl` `Thermostat 3`, `sw` version, `sn` `diyless_<ID>`. Origin `o`: name and URL of the vendor.
  Ours: keep `ids`, so that HA joins the entities to the known device; our own name and URL in `o`, our version in `sw`; `name`, `mf` and `mdl` as in the original, because they describe the device, and names of new entities in HA are made from `name`.

**Climate** [E *discovery_variants*]: availability `~/avail`, `{{value_json.climate}}`; state topic = state message; templates `{{value_json.<key>}}`.

| Object | Name | Unique ID | Mode: key / command | Setpoint: key / command | Current | Action | Range, step | Modes |
|---|---|---|---|---|---|---|---|---|
| `ch_auto` | Central Heating | `diyless_heat_<ID>` | `mode` / `mode` | `targetTemperature` | `temperature` | `action` | `RoomSpMin`..`RoomSpMax`, `RoomSpStep` | `heat off`, with a boiler that cools `heat cool off` |
| `ch_manual` | Heating Manual Mode | `diyless_manual_<ID>` | `mode_manual` | `targetTemperature_manual` | `temperature_manual` | `action_manual` | max(10, `chMin`).. lowest of CH max and the boiler's limits, 10..80; step 1 | `heat off` |
| `dhw` | Domestic Hot Water | `diyless_dhw_<ID>` | `DHWMode` | `DHWSetpoint` | `DHWTemperature` | `DHWAction` | 30..80, step 1, fixed | `heat off` |

**Switch** `schedule`, "Schedule Switch", `diyless_schedulesw_<ID>`: state `scheduleEnabled`, command to `schedule` with the template `{"skd_en": {{ value | lower }} }`.

**Buttons**: `btnDisplayOn` "Turn screen ON" (available: `climate`), `btnDisplayDimOn` "Dim screen" (`screenDim`), `btnDisplayOff` "Turn screen OFF" (`screenOff`). Unique ID `diyless_<ID>_<object>`.

**Sensors** (s) and **binary sensors** (b). For all: unique ID `diyless_<ID>_<object>`, state topic = state message, template `{{value_json.<key>}}`, `state_class` `measurement` (also on binary sensors), `entity_category` `diagnostic`, enabled,
`expire_after` = max(60, 2 × `HaStatePeriod`) s, availability `~/avail` with the key in the last column. Binary: payloads `True` and `False` (HA prints JSON booleans like this).

| | Object | Name | Key | Unit | Digits | Class; icon | Avail. |
|---|---|---|---|---|---|---|---|
| s | `bleBatt` | BLE Battery | `bleBattLevel` | % | 0 | battery | `bleSensor` |
| s | `bleBattVoltage` | BLE Battery Voltage | `bleBatt` | mV | 0 | voltage; mdi:current-dc | `bleSensor` |
| s | `bleRssi` | BLE RSSI | `bleRssi` | dBm | 0 | signal_strength; mdi:signal | `bleSensor` |
| s | `bleLoss` | BLE Loss Rate | `blePacketLossRatio` | % | 0 | mdi:network-strength-1-alert | `bleSensor` |
| s | `bleLastSeen` | BLE Last Seen | `bleLastSeen` | s | 0 | duration | `bleSensor` |
| s | `bleTemp` | BLE Temperature | `bleTemp` | °C | 2 | temperature; mdi:thermometer-bluetooth | `bleSensor` |
| s | `bleHumid` | BLE Humidity | `bleHumidity` | % | 0 | humidity | `bleSensor` |
| s | `otFlameLevel` | Flame Level | `FlameLevel` | % | 0 | mdi:fire-circle | `ot` |
| b | `otFlameState` | Flame State | `FlameState` |  |  | mdi:fire | `ot` |
| s | `otCHTemperature` | CH Temperature | `CHTemperature` | °C | 1 | temperature; mdi:radiator | `ot` |
| s | `otCHSetpoint` | CH Setpoint | `CHSetpoint` | °C | 1 | temperature; mdi:radiator | `ot` |
| b | `otCHActive` | CH State | `CHState` |  |  | mdi:radiator | `ot` |
| s | `otCHUpper` | CH Boiler Temp Limit | `chBoilerUpper` | °C | 1 | temperature; mdi:thermometer-chevron-up | `ot` |
| s | `otCHMax` | CH Boiler Max Temp | `chBoilerMax` | °C | 1 | temperature; mdi:thermometer-chevron-up | `ot` |
| s | `otCHPressure` | CH Water Pressure | `CHPressure` | bar | 2 | mdi:gauge | `ot` |
| s | `otCHRetTemp` | CH Return Temperature | `CHRetTemp` | °C | 1 | temperature; mdi:radiator | `ot` |
| b | `otDhwState` | DHW State | `DHWState` |  |  | mdi:water-pump | `ot` |
| s | `otDhwTemp` | DHW Temperature | `DHWTemperature` | °C | 1 | temperature; mdi:water-pump | `ot` |
| s | `otDhwTemp2` | DHW Temperature2 | `DHW2Temperature` | °C | 1 | temperature; mdi:water-pump | `ot` |
| s | `otOutdoorTemp` | OpenTherm Outdoor Temperature | `OtOutsideTemp` | °C | 1 | temperature; mdi:home-thermometer-outline | `ot` |
| s | `otExhaustTemp` | Exhaust Temperature | `ExhaustTemp` | °C | 1 | temperature; mdi:smoke | `ot` |
| b | `otDiagnostics` | Diagnostic | `DiagnosticState` |  |  | mdi:account-wrench | `ot` |
| b | `otFault` | Fault | `FaultState` |  |  | mdi:water-boiler-alert | `ot` |
| s | `otFaultCode` | Fault Code | `FaultCode` |  | 0 | mdi:chat-alert-outline | `ot` |
| s | `otFaultFlags` | Fault Flags | `FaultFlags` |  | 0 | mdi:alert-box-outline | `ot` |
| b | `otConnState` | OpenTherm Connection State | `OTConnState` |  |  | mdi:connection | `ot`; ours: `climate` (3d-16) |
| s | `piFactorI` | PI factor I | `IntegralTerm` |  | 2 | mdi:alpha-i-circle-outline | `climate` |
| s | `mqttSenTemp` | MQTT Sensor Temperature | `mqttSenTemp` | °C | 1 | temperature | `mqttSensor` |
| b | `mqttSenConnState` | MQTT Sensor Connection State | `mqttSenConnState` |  |  | mdi:connection | `mqttSensor` |
| b | `mqttSenState` | MQTT Sensor State | `mqttSenState` |  |  |  | `mqttSensor` |
| s | `mqttSenLastSeen` | MQTT Sensor Last Seen | `mqttSenLastSeen` | s | 0 | duration | `mqttSensor` |
| s | `mqttOutSenTemp` | MQTT Out Sensor Temperature | `mqttOutSenTemp` | °C | 1 | temperature | `mqttSensor` |
| b | `mqttOutSenConnState` | MQTT Out Sensor Connection State | `mqttOutSenConnState` |  |  | mdi:connection | `mqttSensor` |
| b | `mqttOutSenState` | MQTT Out Sensor State | `mqttOutSenState` |  |  |  | `mqttSensor` |
| s | `mqttOutSenLastSeen` | MQTT Out Sensor Last Seen | `mqttOutSenLastSeen` | s | 0 | duration | `mqttSensor` |
| s | `intSenTemp` | Internal Sensor Temperature | `intSenTemp`; ours: `SensorInt` (F04) | °C | 1 | temperature | `internalSensor` |
| b | `intSenConnState` | Internal Sensor Connection State | `intSenConnState` |  |  | mdi:connection | `internalSensor` |
| b | `intSenState` | Internal Sensor State | `intSenState` |  |  |  | `internalSensor` |
| s | `stmExtSenTemp` | STM32 Ext Sensor Temperature | `stmExtSenTemp` | °C | 1 | temperature | `stm32ExtSensor` |
| b | `stmExtSenConnState` | STM32 Ext Sensor Connection State | `stmExtSenConnState` |  |  | mdi:connection | `stm32ExtSensor` |
| b | `stmExtSenState` | STM32 Ext Sensor State | `stmExtSenState` |  |  |  | `stm32ExtSensor` |
| s | `stmExtSenLastSeen` | STM32 Ext Sensor Last Seen | `stmExtSenLastSeen` | s | 0 | duration | `stm32ExtSensor` |
| s | `dlOutSenTemp` | Diyless Out Sensor Temperature | `diylessOutSenTemp` | °C | 1 | temperature | `diylessOutTempSensor`; ours: removed (3d-17) |
| b | `dlOutSenConnState` | Diyless Out Sensor Connection State | `diylessOutSenConnState` |  |  | mdi:connection | `diylessOutTempSensor`; ours: removed (3d-17) |
| b | `dlOutSenState` | Diyless Out Sensor State | `diylessOutSenState` |  |  |  | `climate`; ours: removed (3d-17) |
| s | `dlOutSenLastSeen` | Diyless Out Sensor Last Seen | `diylessOutSenLastSeen` | s | 0 | duration | `diylessOutTempSensor`; ours: removed (3d-17) |
| s | `owmOutSenTemp` | OpenWeatherMap Out Sensor Temperature | `openWeatherMapOutSenTemp` | °C | 1 | temperature | `openWeatherMapOutTempSensor` |
| b | `owmOutSenConnState` | OpenWeatherMap Out Sensor Connection State | `openWeatherMapOutSenConnState` |  |  | mdi:connection | `openWeatherMapOutTempSensor` |
| b | `owmOutSenState` | OpenWeatherMap Out Sensor State | `openWeatherMapOutSenState` |  |  |  | `climate` |
| s | `owmOutSenLastSeen` | OpenWeatherMap Out Sensor Last Seen | `openWeatherMapOutSenLastSeen` | s | 0 | duration | `openWeatherMapOutTempSensor` |
| s | `wapiOutSenTemp` | WeatherApi Out Sensor Temperature | `weatherApiOutSenTemp` | °C | 1 | temperature | `WeatherApiOutTempSensor` |
| b | `wapiOutSenConnState` | WeatherApi Out Sensor Connection State | `weatherApiOutSenConnState` |  |  | mdi:connection | `WeatherApiOutTempSensor` |
| b | `wapiOutSenState` | WeatherApi Out Sensor State | `weatherApiOutSenState` |  |  |  | `climate` |
| s | `wapiOutSenLastSeen` | WeatherApi Out Sensor Last Seen | `weatherApiOutSenLastSeen` | s | 0 | duration | `WeatherApiOutTempSensor` |
| s | `outdoorTemp` | Outdoor Temperature | `OutsideTemp` | °C | 1 | temperature; mdi:home-thermometer-outline | `ot` |
| s | `wifiRssi` | WiFi RSSI | `WiFiRssi` | dBm | 0 | mdi:signal | `climate` |
| b | `scheduleState` | Schedule State | `scheduleEnabled` |  |  | mdi:connection | `climate` |
| b | `dispLit` | Display Backlight State | `dispLit` |  |  |  | `climate` |
| b | `dispDim` | Display Dim State | `dispDim` |  |  |  | `climate` |
| s | `dispOnLvl` | Display On Level | `dispOnLvl` |  | 0 |  | `climate` |
| s | `dispDimLvl` | Display Dim Level | `dispDimLvl` |  | 0 |  | `climate` |
| s | `dispCurrLvl` | Display Current Level | `dispCurrLvl` |  | 0 |  | `climate` |
| s | `ambLight` | Ambient Light Level | `ambLight` |  | 0 |  | `climate` |
| s | `uptime` | Uptime | `uptime` | s | 0 | duration | `climate` |

### 4.8 Keeping the PID integral

So that a restart does not begin with an empty integral [C 42022018, 42021c04; not run as a whole]:

- Published retained to `diyless_thermostat_<ID>/iterm` as `<value, 4 decimals>;<Unix time>`, when it changed by more than 0.1 and the time is known.
- After a start the retained message is used if it arrives within 10 s, fits the limits and is not older than 43 200 s (12 h); only without such a message the value from RTC memory [E `01-integral.json`; rules: 01, 4.12]. If the clock is not known, the thermostat waits up to 120 s for it, then drops the value.
- `IntegralTermRestored` tells that this is finished.
- The message is judged when it arrives (01, 4.12), and it arrives only once per connection. The original looks at the number and at the highest setpoint, never at the algorithm. A message before the first settings pass would only miss the user's CH max: more is taken, never less [E].
  It does not happen: the main loop applies the settings in every pass, and the client starts at the earliest 0.5 s after there is an address [C].
- Ours also looks at the algorithm (H14). Before the first settings pass this is the default, PID, so the trim of a Hybrid user (say 3.2) would be refused and lost. **So: connect to the broker only after the settings were handed over once**, or keep the message until then.

## 5. Timing

| What | Value |
|---|---|
| MQTT pass | 250 ms |
| state, availability | `HaStatePeriod`, 2 × `HaStatePeriod` |
| `expire_after` | max(60, 2 × `HaStatePeriod`) s |
| received temperature valid | 120 000 ms, also across the wrap of the ms counter [E] |
| boiler counts as lost | 60 000 ms |
| reconnect | 10 s; login refused 30 to 960 s |

## 6. Constants

Topics, names and limits as above. `HaStatePeriod` default 5 s. Limits of the hot water entity 30 and 80 °C are fixed in the code.

## 7. Test vectors

- `specs/vectors/03-mqtt.json`: *commands*, *discovery*, *discovery_variants*, *first_state_messages*, *messages_over_time*, *state_differences*, *availability*, *subscriptions*, *log_formats*, *log_format_3_overflow*, *commands_texts_and_rounding*, *received_room_values*,
  *commands_after_a_change_of_the_topics*, *action*, *room_temperature*, *number_texts*, *fault_flags*, *sources*, *whole_numbers*, *messages_in_10_s*.
- `specs/vectors/03-pushed-values.json`: *expiry*, *values_in_sequence*, *outside_from_opentherm*, *outside_before_any_value*, *counter_wrap*.

Both from `tools/re/gen_vectors_03b.py`. Key order and spacing of the JSON need not match; keys, types, values and the digits of the numbers must. The digits are only in *number_texts*, as texts: a comparison of the other lists as numbers does not see them.

## 8. Defects in the original

| No. | What | Verdict | Ours |
|---|---|---|---|
| 3d-1 | Outside temperature: control uses 0.0 °C before the first value and the last value for ever after the sender is gone. Curve and Hybrid then work with a wrong value and nothing is shown except the entity's state | **Proven** (*expiry*, *outside_before_any_value*) | no value before the first and after the limit; what curve and Hybrid do then: spec 01, 8.4 |
| K73 | Outside temperature expires after 2 min, the page says 15 | **Proven** for the display and HA; **Refuted** for control. Room: 120 s, Proven | one constant for room and outside, `PUSH_LIMIT` = 960 s (spec 01, 8.5): the page asks for a value every 15 min, the thermostat waits one minute longer. The same time replaces the 120 s of waiting for the first value and the limit behind `mqttOutSenConnState` |
| K72 | Outside temperature by MQTT not accepted, or only after a restart | **Refuted** for 3.0.0: the first value is used at the next pass. By REST it is never accepted: 3c-3 | copy |
| K31 | Heating curve does not find the outside temperature sent by MQTT | **Unproven**: with source 2 the value is selected for control at the next pass (*expiry*); what each algorithm does with it: 01, 04. With the default source "Auto" it is dropped, which looks the same to a user | copy |
| 3d-2 | No last will: climate entities stay "available" when the thermostat is off | **Explained** [C 42019ccc: the fields for it stay empty; `avail` is not retained] | last will on `~/avail` with all keys `offline`; retain `avail`, also the ordinary ones, and send it after every connection |
| 3d-3 | Boiler lost: numeric keys become `""`. HA cannot use that as a number; same for binary sensors, which expect `True` or `False` | sent values **Proven**; effect in HA not tested | `null`, as for the sensors |
| K81 | keys missing while a sensor is down | **Refuted** for the keys that have entities, except `WiFiRssi`. `SensorExt`, `SensorInt`, `BoardReset` are missing at times but have no entity | copy |
| K80 | broken characters in `temperature`, `temperatureRaw` | **Refuted**: both are numbers or `null` | copy |
| 3d-4 | `tempSource` 2 or `Bluetooth` erases the sensor's address | **Proven** | change the source only; the stored address stays. If none is stored, the command is ignored |
| 3d-5 | `max_modulation` cut to 8 bits | **Proven** | ignore values outside 0..100, also -0.6; 17.7 is 17 as in the original; setpoints: 3c-8 |
| 3d-6 | "Heating Manual Mode" is announced with highest = lowest = 10 °C as long as the boiler's limits are not known, and CH max is not set. It is only corrected at the next settings change | announcement **Proven**; that it stays so: **Explained** [C 4200f098: only settings changes trigger it] | as long as the limits are not known 10..80; announce again when `ch_upper` or cap changes |
| 3d-7 | 74 discovery messages after every setpoint change | **Proven** | announce after every connection, and when the text of a discovery message has changed (keep a checksum per message). Without the first part a broker that lost its data would never get them again, which today the needless repetition repairs |
| 3d-8 | Schedule topic is not sent when only the text changes | **Proven** (*messages_over_time*, 31 s) | send on every change |
| 3d-9 | `cool` is a possible `mode` in the state, but not always in the announced `modes` | **Proven** | announce `cool` always when the state can send it |
| 3d-10 | OpenTherm log with `OtMqttOut` 3 ("text with time"): a line with a 10-digit time and a word of 8 digits (nearly every answer) does not fit its 20-byte buffer. The stack check then stops the program; the thermostat **restarts**, if ESP-IDF's usual setting is used. Only with this log setting, default is off. Certain from 1 000 000 000 ms (11.6 days) after the start; from 100 000 000 ms (27.8 h) if the lowest byte of the stack guard value is not 0 | **Proven** (*log_format_3_overflow*; code at 0x4201b3b8). [?] ESP-IDF fills the guard with a random value at each start, so 27.8 h is the likely case. Not seen on hardware | a buffer of 24 bytes, length-checked printing; 8 digits always (spec 02, 9.3) |
| 3d-11 | after a change of `mqttIdTopics` the **outside temperature** goes on being compared with the old topic until a restart, and `schedule` until the schedule runs again, or until a restart if it had not run before (4.6). HA is told the new topics, so its schedule switch does nothing. The room value, all other commands and the buttons use the new ones | **Proven** (*subscriptions*, *commands_after_a_change_of_the_topics*). An earlier text here (no command is heard until the next connection, B52) was wrong: the vector had been made without the pass that breaks the connection | everything on the new topic (B141); break and connect again like the original |
| 3d-12 | the MQTT outside entities are "unavailable" unless the **room** value comes by MQTT too | **Proven** for the messages (*availability*, *discovery*) | own key `mqttOutSensor` in `avail`; keep `mqttSensor` |
| 3d-13 | a room value that is 49.7 days old counts as fresh again for 2 min, because the ms counter has gone round once | **Proven** (`03-pushed-values.json`, *counter_wrap*) | once expired, stay so until a new value |
| 3d-14 | a command that the broker has kept acts again at every login, also after months; a kept target also ends a boost | **Explained** [C 0x4201a13c] | ignore it, one log line; not the two temperatures, not `iterm` (`design-decisions.md`, no. 72) |
| 3d-15 | a kept room or outside value counts as fresh at every login | **Explained** [the same] | take it only while there is no value since the start; the first live value after it passes the jump filter (no. 72) |
| 3d-16 | `otConnState` cannot tell that the boiler is lost: its availability `ot` goes offline at the same moment, so it is "unavailable" and not "off" | **Explained** by 4.7 and `ot`; seen in Home Assistant with our 1.0.0, which has the same messages | availability `climate`. Side effect: an automation on "unavailable" no longer notices a lost boiler |
| 3d-17 | no fault of the original: the four entities `dlOutSen...` of the vendor's weather service, which ours never asks (`design-decisions.md`, no. 65) | - | not announced, but removed with an empty retained message after every login; the keys in state and `avail` stay. The original announces them again |
| K82 | Bluetooth entities unavailable on T3 | **Unproven** here: depends on the Bluetooth part (05) | copy |
| K83 | announced as Thermostat 1 | **Refuted**: "Thermostat 3" [E] | copy |
| K88 | schedule flag always false or inverted | **Refuted**: follows `scheduleEn` [E]; the switch sends the right command | copy |
| K92 | manual setpoint: HA steps of 1, value rounded to 0.1 | **Intended** by the vendor; [E] | copy |
| K48 | TLS stops after an update | intended: certificate and name are checked [C] | copy |
| K49 | large messages dropped | **Unproven**: up to 16 384 bytes are put together, more is dropped [C]; not run with a broker | copy |

Contradictions in vendor texts, decided by the code: log topic is `~/otlog`, not `~/ot`; `mode_manual` takes `heat`, not `manual`; `chmax` and `max_modulation` have no range; expiry is 2 minutes.

## 9. Differences between versions

- Topics without ID are from before 1.10 (V15); the setting keeps them alive. Entity and key names changed in 2.1 (V04).
- Settings changes, not only the period, trigger messages. Default period 1 s before 3.0.0, 5 s now (V02#30, V27).
- The vendor's open examples use other topics (`opentherm-thermostat/.../get`, `/set`). 3.0.0 has none of them.

## 10. Open questions

1. Connection, reconnection, TLS and message assembly were read, not run. A test with a real broker and Home Assistant is needed, best with a real 3.0.0 beside ours.
2. The retained PID integral was read, not run as a whole.
3. [?] `FaultFlags` is text but announced with `state_class` `measurement`; HA may refuse texts there. Not tested.
4. [?] The value of the stack guard at run time (3d-10), and what the firmware does after a failed stack check (restart is ESP-IDF's usual setting). Neither was checked in the image or on hardware. The overflow itself does not depend on it.
