# 05b Temperature sources

Firmware 3.0.0 (stock image). Evidence tags as in `specs/README.md`: [E] run in the emulator, see `vectors/05-ble.json` and `vectors/05-sensors.json`; [C] read in
the machine code with address; [W] public source (IDs in `docs/sources.md`); [D] seen on a device; [?] assumption, repeated in section 12.
**Choosing** a source, the failure state and the filter are spec 01 (4.2 to 4.4). This file says how each source gets its value and when it counts as working.

## 1. Purpose

| Setting value | Room source | Setting value | Outside source |
|---|---|---|---|
| 0 | built-in sensor (section 4) | 0 | external sensor (5) |
| 1 | pushed by MQTT or REST (6) | 1 | boiler, OpenTherm ID 27 (spec 01, 02) |
| 2 | Bluetooth thermometer (7) | 2 | pushed by MQTT (6) |
| 3 | external 1-Wire sensor behind the STM32 (5) | 3, 4, 5 | DIYLESS, WeatherAPI, OpenWeatherMap (8) |
| | | 6 (default) | like 1 [C 0x4202bfd4] |

## 2. Interface of every source [C 0x4202c100]

`enabled`, `ready` (has something to say), `good` (value can be trusted now), `temperature`, `seconds since the last value`. The settings pass asks all of this about the chosen room source only.
**Outside sources are only asked for the temperature; nobody looks at `good`** [C 0x4202bfd4].

## 3. When is a source "failed", when "OK" again?

This is the table that `F01` (fallback to the built-in sensor) builds on. "Failed" = `ready` and not `good`. No source counts errors: one bad report or one expired time is enough, and one good value ends it.
"Seen in" = next settings pass, 50 to 70 ms later (05a, section 5).

| Source | Timeout | Implausible value | Failed when | OK again when | Never produced a value since the start |
|---|---|---|---|---|---|
| **Built-in** | none | dropped silently, old value stays | **never** [E] | - | not `ready`, so not reported as failed, for ever [E] |
| **MQTT / REST** | 120,000 ms (good up to and including 120,000) | text that is not a number, or the first jump of more than 50 %: ignored, does not count as a sign of life | no accepted value for 120 s | next accepted value | failed 120 s after the first settings pass [E] |
| **Bluetooth, broadcast** | 3 x average interval, at least 90 s, at most 480 s. **180 s right after the start**, because the average starts at 60 s | ours: outside -40 to 85 °C (7.3) | newest temperature older than that | next accepted packet | not `ready`, so not reported as failed, for ever [E]. The start limit of 180 s from the start of listening is cleared in the pass in which it ends (B118) |
| **Bluetooth, connected** (stock Xiaomi firmware) | 240 s | ours: outside -40 to 85 °C (7.3) | last successful read older than that | next successful read | as broadcast [E] |
| **External 1-Wire** | **none**: if the STM32 stops reporting, the last value stays good (tested for 1 h) | not finite, below -55 or above 125 | the last report was implausible (4095.94 = no sensor, -127 = bus error) | next plausible report | not `ready` until the first report |

What F01 must therefore add itself:
- a time limit for the built-in sensor, and for the external sensor when reports stop. The original has none to reuse;
- "never ready" as a failure, for the built-in and external sensor;
- **reading the built-in sensor all the time.** In 3.0.0 it is read **only while it is the selected room source** (0x4202c1e4; [E]: no bus traffic with another source). This confirms the vendor's statement.
  After switching back, its old value, however old, is used at once until the next reading about 5 s later [E].

## 4. Built-in sensor (AHT20) [C 0x42039f88, 0x4203a07c, 0x42043ca8] [E]

- I2C address 0x38, 400 kHz, 50 ms transfer timeout. The driver is SparkFun's AHT20 library, ported (build recipe).
- **Start:** check presence (second try after 20 ms), wait 40 ms, read the status. If not calibrated: send the initialisation, start a measurement, wait 75 ms and up to 102 more polls of 1 ms.
  If anything fails, the whole start is repeated in every poll.
- **Polls** at 5000 ms intervals alternate: one starts a measurement (AC 33 00), the next reads 7 bytes. So there is **a new value about every 10 s**. If the sensor is still busy, the result is read in the next poll.
  Before each result one status byte is read: bit 7 set means busy. A failed status read counts as not busy. Bit 7 inside the 7 bytes is not looked at. After a wrong checksum the next poll starts a new measurement [E].
- **Checks on a reading:** CRC-8 (polynomial 0x31, start 0xFF) over the first 6 bytes must match; then -40 <= T <= 125 and humidity <= 100. Otherwise the reading is dropped without a trace, and the old value stays.
- T = raw / 2^20 x 200 - 50; humidity = raw / 2^20 x 100, cut to whole percent.
- **Offset** setting `intSensorOffset`, steps of 0.05 K, accepted within +/-6.3 K; outside that the earlier offset stays [E]. The range check of a reading comes before the offset, here and for the external sensor (125.0 with +6.3 gives 131.3) [E].
  The outside value of the boiler (ID 27) uses the stored steps unchecked (-6.4 to 6.35) [E].
- `ready` and `good` become 1 at the first successful start and never go back.

## 5. External sensor (1-Wire, through the STM32) [C 0x4202a598] [E]

- The STM32 sends a finished temperature as float in its status message (spec 02), about every 5 s [W V22]. The ESP32 never sees the 1-Wire bus.
- Accepted: finite and -55 <= T <= 125, limits included. **+85.0 is accepted**, -127 and 4095.94 are not.
- A rejected report sets "not good" at once; the last good value is kept.
- Offset: `intSensorOffset` when it is the room source, `extSensorOffset` when it is the outside source. If it is both, `extSensorOffset` is used for both [E].
- The settings for spike filtering (`OwFaultThrsh`, `OwFaultCntIgn`) have no effect in 3.0.0 (spec 01, H16).

## 6. Pushed values (MQTT, REST) [C 0x4201f5bc, 0x4201f730, 0x4201f878] [E]

- Topics `diyless_thermostat_<id>/cmnd/things/thermostat/properties/temperature` and `.../outside_temperature`. With the setting `mqttIdTopics` off, without `_<id>`.
- REST: `roomTemp` in `/api/set` goes to the same object, and only if the MQTT source is selected. `outsideTemp` is read there but **has no effect** [C]; spec 03 found the same [E].
- Text: spaces at both ends are allowed. Refused: empty text, anything after the number, decimal comma, `nan`, `inf`.
- **Jump filter:** works only if the last accepted value is 1.0 or more. A change of more than 50 % of it is ignored once; a second one in a row is believed. Exactly 50 % passes. Consequence:
  from 5 to 8 °C outside, the first value is dropped; from -5 to 30 nothing is dropped. Exact arithmetic in spec 01, 4.2.
- **Limits:** ours ignores a value outside -40 to 85 °C (spec 01, H12).
- No offset is applied.
- Age limit 120 s for the room. The outside value is shown as not connected after 120 s, but stays in use (K73).

## 7. Bluetooth thermometer

### 7.1 Scan [C 0x4203a43c]
- Passive, **duplicate filter off**, no filter list: every packet reaches the parser. Interval 93.75 ms (150 units), window 75 ms (120 units); only while
  the update flag 0x3fca6d8c is set the window is 50 ms (80 units) [C 0x4203a5a0, 0x4203a608] [E]. The scan for the user has the same values. Each scan lasts 10 s, then it is started again.
- Scan for the user (screen, web, console): 30 s, given up after 31 s, at most 10 devices. A device already in the list is not brought up to date. The 11th is left out [E].
- Only addresses that start with **a4:c1:38** are considered. The configured address is compared as text.
  The address is stored and compared as sent, by the page and by `/save-sensor-config`; the scan gives lower case, so an address in upper case is never found, without any message [E]. If it does not have 17 characters it is emptied, the source is not ready, log "Invalid address" [E].
- **Another address:** the same one again does nothing. A new one: not `ready`, counts 0; average, last counter and old values stay, and the first packet is not counted if its counter equals the last one [E]. The time of the last value is cleared too, so the first value does not change the average (47,500 stays 47,500) [E].
  **Source off:** not `ready`, everything else stays, the last counter too: the first packet after switching on is counted and averaged by its difference, as if there had been no pause (counter 10, off, on, counter 14: received + 1, lost + 3) [E].

### 7.2 What is accepted [E]
Only the **first** service-data field (type 0x16) of a packet is looked at; one too short for a UUID is skipped [E].

| UUID | Packet | Result |
|---|---|---|
| 0x181A | field with exactly 15 data bytes: **pvvx custom format** with flags | accepted |
| 0x181A | pvvx custom without the flags byte, ATC1441, all encrypted variants | ignored |
| 0xFCD2, 0x181C, 0x181E | BTHome v2 and v1 | ignored |
| 0xFE95 | MiBeacon of the stock LYWSD03MMC (packet 21 bytes with field 14, or 31 with 12) | contents not used; it triggers **connected mode** (7.5) |

So "decryption" does not exist, and today's default of the pvvx firmware (BTHome v2) does not work with this thermostat. All twelve published example packets of
`ble-thermometers.md` were given to the original parser; the 19-byte custom packets were the only ones taken.

What the thermometers send (N1 to N9: sources in `docs/research/bluetooth-thermometers.md`; packets to play back: `tests/data/ble/thermometers.json`):
- **21 bytes, field 14:** the stock thermometer that was never added to the Xiaomi app [W, N1 to N3]. One that was added sends 19 bytes (field 12) without a value, and 30 or 29 bytes encrypted [W, N1]; 19 and 30 bytes were tried and are ignored [E].
- **31 bytes, field 12:** has the size of those 19 bytes plus the 12 bytes of the name `LYWSD03MMC`. The name is known as scan response [W, N4], which a passive scan (7.1) does not ask for, so this branch is probably never reached on the air [?].
- **BTHome v2** is what pvvx sends after flashing since commit 1ba0980 of 2024-03-10, first in release 4.7 [W, P12]. A thermometer set to custom goes back to it when an update to 5.8 or newer clears its settings [W, P12], and
  according to users also after an empty battery [W, pvvx issue 585]. Together with the thermometers added to the app this explains K70.

### 7.3 Fields of the custom format
Temperature signed 16 bit, little-endian, 0.01 K; divided by 100 (connected mode: multiplied by 0.01, the last bit can differ); humidity unsigned 16 bit, 0.01 %, cut to whole percent, of which 8 bits are kept [E]; battery in mV; battery in %; packet counter. The address inside the packet and the
flags are not checked. Ours: a temperature outside -40 to 85 °C is no value (`../docs/design-decisions.md`, no. 76). Signal strength is that of the packet.
0.00 °C with 0 % humidity is therefore a good value [E]. pvvx up to 4.7 sends it when its sensor chip has not answered since the start (concluded from the source [W, P12, tag v4.6]).

### 7.4 Age, interval and loss [E]
- **The age restarts only with an accepted packet that carries a temperature**, also when its counter is the same as before. Other packets from the same sensor do not count.
  pvvx up to 4.7 (the vendor recommends 4.6 [W, V02#7]) repeats the last packet for ever when its sensor chip stops answering [W, P12, tags v4.5 to v4.7]: the old value stays good without a limit (tried for 10 minutes [E]). From 4.8 on it sends packets without a value, and the sensor is failed after the age limit [E].
- `difference` = new counter - old counter, 8 bit. 0: nothing is counted. New above old: received + 1, lost + difference - 1. New below old (wrap or restart of the sensor): nothing is counted. A difference of 255 counts nothing [E].
- The first packet counts as received unless its counter is 0.
- Average interval, start 60,000 ms: for a difference of 1 to 32, average = (3 x average + elapsed / difference) / 4, in whole ms, all in 32 bits.
  Unchanged if no time has passed, if the last value was noted at counter 0, or if the difference is not 1 to 32. 5 ms for 10 packets counts as 0 ms per packet [E].
- Age limit = 3 x average, limited to 90,000 to 480,000 ms, limit included. A sensor sending every 10 s is therefore failed after 90 s, one sending every 5 minutes after 480 s.
- Loss in % = lost x 100 / (lost + received), whole number. Text for page and screen: `<percent>% (<received> / <lost>)`, or `--`
  before anything was counted [C 0x4203af58]. Loss is 0 and the text `--` as long as there is no value since the last choice of address or source, or nothing was counted [E].

### 7.5 Connected mode for the stock firmware [C 0x4203ab08] [E]
- Service `ebe0ccb0-7a0a-4b0c-8a1a-6ff2997da3a6`, characteristic with the same ID but `ebe0ccc1`. Value: temperature signed 16 bit x 0.01, humidity 8 bit, battery mV 16 bit. Longer values
  are accepted, shorter ones refused. Five zeros are accepted as 0.00 °C, 0 %, 0 mV [E]; only three zeros have been reported from a real thermometer [W, N7], and those are refused [E].
- Battery % = (mV - 2200) / 9, with 100 from 3100 mV and 0 up to 2200 mV.
- Next read after 120 s; after a failure 2 s, or 5 s if a value exists. A failure after connecting (service, characteristic, value) closes the connection first: 0.5 s more; a failed connect and a cut read have no such 0.5 s [E; 5.5 s: C]. Connection timeout 12 s, each further step 5 s.
- **On:** one stock packet of the configured sensor, outside a user scan. Reads then repeat without further packets. After a success the Bluetooth stack is off until the next read; the pause starts 0.5 s after the value, when the connection is closed.
  An invalid address leaves counts, mode and handles, but no read follows any more; the value of a read under way is dropped, a failure counts as lost [E]. **Ends** only with a new valid address, source off or on, a user scan or the 68 s reset; custom packets do not end it, and the 240 s limit stays. After the first success the handles are kept: connect, then read at once. They are forgotten with a new valid address and after a failed read; the same address, an invalid one, or source off and on keep them [E].
- Every read has a number (8 bit) that acts like the packet counter: success = received + 1 and the average is updated, failure = lost + 1. The read with number 0 (every 256th) is not counted if it succeeds [E].
  A failed read also becomes the last number, so the next value has difference 1, also after several failures; the average takes the time since the last value, undivided (60,000 -> 76,525 after 126,100 ms) [E].
- **During a read:** a new address, source off and the start of a user scan close an open connection; a read cut by that is a failed read (lost + 1; pause 2 s, or 5 s if ready). If its value still comes [E]:
  new address: dropped, nothing counted, pause 120 s from the value on, without the 0.5 s, handles kept; source off: value and count are taken, not ready from the next pass on; user scan: value and count are taken as usual.
  With a new address the lost + 1 of a cut read goes to the new counts and the read number becomes the last counter: packets 50 and 51 then give 1 / 49 and 2 / 49.
- A user scan started in the 0.5 s after a value: B124.
- **The 68 s are for a read that hangs, not for one that is refused.** They run from the start of each read, no step renews them, and every end of the read, good or bad, ends them [C 0x4203ab08]. A refused or failed connect ends the read at once or after its 12 s,
  so the limit is never reached; no refusals are counted. The next try comes after 2 s (5 s if a value exists), without a limit in number and time. Before each one a running scan and a connect under way are cancelled, nothing more is reset [C].
  - **After 68 s in the same read** (from 54 s on a warning every second): host **and** controller are stopped, taken down and set up again; connected mode ends, the normal scan returns. The unit goes on; value, its time, counts and "next read" are not touched, so the age goes on [C 0x4203b130].
  - The next stock packet switches connected mode on again. If the hanging read has ended by then, a new one starts with new 68 s, so this can repeat without a limit. If it still hangs 68 s after the reset, the unit restarts (after 1 s), but only once that packet has arrived [E].
  - Independent of all this: after **every good read** host and controller are taken down, and set up again when the next read is due [C 0x4203b06c, 0x4203b35c]. A Bluetooth part that refuses for good is therefore set up again after a good read, or when the source is switched away and back; never because of the refusals.
- Age and "next read" are signed or plain differences of the 32-bit counter: B117, B119.

### 7.6 How it uses NimBLE [C 3.0.0, read 2026-12-30; functions: 7.1, 7.5]
- **Source not Bluetooth and no scan of the user:** the radio is silent, no `ble_gap_disc`. NimBLE is initialised at every start and idles. Switching the source away from Bluetooth stops and
  deinitialises it (`nimble_port_stop`, `nimble_port_deinit`; not during a connected read); it is initialised again when Bluetooth is chosen or the user scans.
- **Next scan:** the end event only clears "listening", the main loop scans again in its next pass, no timer. Own address type 0, filter policy 0, not limited. Return 0 and 2 (`BLE_HS_EALREADY`) count as started.
  Any other error: log line, next try in the next pass; a positive one also starts the 180 s of "never ready" anew. Host not in step: `ble_gap_disc` is not called, a warning, next pass again.
- **Connected read,** in a task of its own (3,072 bytes, priority 1, core 0): `ble_gap_disc_cancel` and `ble_gap_conn_cancel` (results ignored); `ble_gap_connect` with own type 0, peer type 0 (public), 12,000 ms, default parameters;
  `ble_gap_conn_find`; only without kept handles `ble_gattc_disc_svc_by_uuid` and `ble_gattc_disc_chrs_by_uuid` ("found" counts at `BLE_HS_EDONE`); `ble_gattc_read`; `ble_gap_conn_rssi`; `ble_gap_terminate` 0x13, then 500 ms.
  No MTU exchange, no pairing, no other connection parameters. No scan at all while the mode is on.
- **Scan of the user,** refused while one runs: stack on if it is off (waits up to 500 ms for the host) -> mark -> connected mode and connection ended (0x13) -> running scan cancelled -> list emptied -> limit now + 31,000 ms -> `ble_gap_disc`
  30,000 ms. If that fails the caller gets "no" (web: 500 `already in scan mode`), the list is empty and the normal scan returns in the next pass; if the host was not in step, nothing was touched.
  **The 31 s are checked only if the source is Bluetooth:** with another source a lost end event leaves "scanning" on for ever and every new scan is refused.

## 8. Weather services [C 0x42038154, 0x420384f0]

| | DIYLESS | WeatherAPI | OpenWeatherMap |
|---|---|---|---|
| Host and path | `tel.diyless.com/weather` | `api.weatherapi.com/v1/current.json` | `api.openweathermap.org/data/2.5/weather` |
| Parameters | `lat`, `lng`, `mac` = device ID | `key`, `q` = lat,lon, `aqi=no` | `lat`, `lon`, `units=metric`, `appid` |
| Temperature, feels-like | `temperature`, `perceivedTemperature` | `current.temp_c`, `current.feelslike_c` | `main.temp`, `main.feels_like` |
| Every | 900 s | 600 s | 600 s |
| Old after | 1200 s | 900 s | 900 s |

- All by plain HTTP, so position and key can be read on the way. The DIYLESS service also gets the device ID.
- **Ours:** WeatherAPI and OpenWeatherMap in the same way (`design-decisions.md`, no. 64). The DIYLESS service is never asked; a stored source 3 stays and takes the boiler's value, if there is one (no. 65).
- Neither key nor position is checked: with the defaults it asks for 0,0 and with an empty key [C]. Ours asks only with both (`design-decisions.md`, no. 71).
- Position with 6 decimals, the key unchanged, no header fields of its own [E 0x42038f14, 0x420389f4]. Ours encodes characters of the key that may not stand in an address.
- Time limit 10 s for each call of ESP-IDF's HTTP client [E 0x420384f0].
- A new key waits for the next regular request [C]. A service chosen or moved from 24.9 to 49.7 days after the start is not asked before the counter wraps [E: day 30]. Ours asks at once in both cases (B181, B182).
- Works only while selected and Wi-Fi is up; restarts when the position changes. Retry after 60 s, or 6 s if this service has never answered, but only in the first 5 minutes after the start of the device [E, C 0x420381a4]. A new choice, position or key does not start the 5 minutes again.
- An answer with neither a length nor chunks, ended by the server closing the connection, is read completely and then refused, however short it is: ESP-IDF's `esp_http_client_perform()` ends with error 0x700c (incomplete data), which counts as a failed request
  [C 0x420c0580, 0x420bf600, 0x420bf0a8, 0x420bda30; W esp_http_client.c 5.5.5]. If the server leaves the connection open instead and sends nothing for 10 s, the same answer is used [C].
  With a length or chunks everything is read; there is no size limit but the memory [C 0x4203b734].
- An answer counts only if both numbers exist and lie between -50 and 85.
- The age counts from the answer, not from the time of the measurement, which is not read: old data of a weather station stay "live" as long as the service answers. Ours, too.
- A warm value that is wrong (another place, or up to 85) leaves the house cold as long as it is answered: the band around the room setpoint of the heating curve only protects from too much heat. Ours, too.
- After a change of the place the old value stays in use until the new place is answered. Ours: up to 15 min, in the curve 4 h more.
- "Old" is only used for display: **the control keeps the last value without limit**, and 0.0 before the first answer (spec 01, 4.4).

## 9. Texts
"Sensor error" on the screen when the room source failed (05c); "Invalid address" for a bad Bluetooth address; "--" where a BLE value is missing. Status words of page and MQTT: spec 03.

## 10. Test vectors

| File | Content |
|---|---|
| `05-ble.json` | 78 single packets, 19 sequences (interval, loss, repeats, wrap, silence), 29 connected-mode values |
| `05-sensors.json` | AHT20 conversion and limits, offsets, 7 AHT20 timelines, external sensor, pushed values |

Made by `tools/re/gen_vectors_05_ble.py` and `gen_vectors_05_sensors.py` from the original machine code. Two points differ on purpose or by tool: hexadecimal number text is not in the vectors (the
emulator's number parser does not model it), and the timelines step in 100 ms or more.

## 11. Defects in the original, and what we should do

| No. | Finding | Verdict | Do |
|---|---|---|---|
| 1 | **0.0 °C counts as a good reading for about 5 s after every start**, also when the sensor is connected late. The temperature filter starts there. Room 21.5, target 20, factory PID, CH max 60: 60 °C is requested for about 5 min, heating lasts about 9 min in all; with a real first value 0 s [E] | **Proven**; spec 01 H3 | not `good` before the first real reading; from then on `good` until the time limit |
| 2 | **K08**, one false 0 °C while running. **From bus errors: Refuted.** The checksum is checked; a 0 needs the exact raw value 0x40000 with a matching checksum. Zeros on the bus give -50 or a wrong checksum, both dropped [E]. **If the sensor itself sends 0 with a right checksum, it passes** (spec 01) | Refuted as a bus error; the start (1) is the likelier cause [?] | 1. No check against the last value (spec 01, K08) |
| 3 | **A dead built-in sensor is never reported**, its last value is used for ever; an absent one is never reported either | **Proven** [E]; spec 01 H2, H4 | `WIRED_SENSOR_LIMIT` = 120 s, also since the start (spec 01, 8.4) |
| 4 | Built-in sensor frozen until the next wrap of the millisecond counter, about 1 in 100 per 49.7 days | **Proven** [E]; spec 01 H20 | spec 01, H20 |
| 5 | External sensor: no time limit when the STM32 falls silent | **Proven** [E] | the same 120 s, also since the start (spec 01, 8.4) |
| 6 | K09: +85 from the external sensor is accepted, -127 is not | +85 **Proven**, -127 **Refuted** [E] | spec 01 |
| 7 | K75: 4095.9 shown for a missing sensor | **Refuted** for 3.0.0: rejected [E] | copy |
| 8 | K73: pushed values expire after 2 min, page says 15 | **Proven** for the room [E] | `PUSH_LIMIT` = 960 s for room and outside (spec 01, 8.5) |
| 9 | K72: outside value by MQTT not accepted | **Refuted** for 3.0.0, except for the first jump of more than 50 % [E] | drop once if the change is more than `PUSH_JUMP` (10 K), room and outside, also below 1 °C; the rest as in the original. 10 K is the same as today for a room of 20 °C. The dropped value counts as a sign of life (spec 01, H12): with one value every 15 min a single wrong one would otherwise be a sensor failure |
| 10 | K70: other thermometers are not found | **Explained**: address prefix and one packet format only | copy. More formats and addresses would be a new function |
| 11 | K71: Bluetooth timeout too short | the times are **Proven** [E]; that they are too short is a matter of taste. A sensor averaging 10 s is failed after 90 s | copy |
| 12 | K78: built-in sensor "hangs" | 3 and 4 fit | as 3 and 4 |
| 13 | K77: built-in sensor 1 to 2 K too warm | hardware, **Unproven** here | copy the offset; F01 learns the difference |

## 12. Differences between versions
2.2 log (V22) shows the same 180 s for Bluetooth. 2.2.3 reports the built-in sensor good from first contact too, and does not check the range (spec 01, section 9). The connected mode and its watchdog
were not compared.

## 13. Open questions
1. [?] Does a real unit show 0.0 °C for 5 s after a restart with the built-in sensor? A look at the values of a real unit would settle it.
2. [?] Was report K08 a restart? The report does not say.
3. [?] Interval of the STM32's reports: 5 s in one log, 20 s according to a user.
4. [?] Can the STM32 send exactly 85.0 when a DS18B20 loses power? Bench test.
5. [?] Whether newer LYWSD03MMC units still use addresses starting a4:c1:38.
