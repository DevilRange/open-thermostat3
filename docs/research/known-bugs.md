# Reported bugs of the closed firmware, 2.x and 3.x

Collected 2026-12-29 from all public issues of the vendor's GitHub repositories (T1, T2, T3, ESPHome, Home Assistant sample; every issue and comment read) and
the public forum threads that mention the stock firmware. Source IDs as in `docs/sources.md`; `V01#83` = T1 repository issue 83, `V02` = T3
repository, `V03` = T2 repository, `V06` = ESPHome T3 repository, `V09` = Home Assistant sample repository.

- Everything is a USER claim unless marked VENDOR or LOG. Many have one reporter only; the column "Reports" gives the number of independent reporters.
- "Fixed" is what the vendor's release notes say (V04). We verified nothing on a device.
- **Copy?** `NO` = do not reproduce. `INTENDED` = the vendor means it this way, so parity includes it unless decided otherwise. `OPEN` = cause unknown, decide after analysis.
  `HW` = probably hardware or wiring. `USER` = no firmware bug.

Links: `https://github.com/diyless/<repo>/issues/<number>` with repo `opentherm-thermostat` (V01), `opentherm-thermostat3` (V02), `opentherm-thermostat2` (V03),
`esphome-opentherm-t3` (V06), `home-assistant-opentherm-thermostat` (V09), `ot-thermostat-flasher` (V10).

## 1. Safety first

The seven that matter most for S1 to S5 of `docs/architecture.md`:

| ID | One line | State in 3.0.1.alpha |
|---|---|---|
| K01 | OpenTherm link lost -> boiler heats for days | fixed in 3.0.0 according to the vendor; not verified |
| K02 | Mode Off + failed sensor + "keep heating" -> boiler heats | no fix mentioned |
| K03 | CH min + heating curve -> heating request flips every few seconds, for hours | fixed in 2.2.3 |
| K06, K07 | Outside temperature lost or restarted at 0 °C -> far too hot water requested | open |
| K08 | One false 0 °C reading -> heating starts | open for the T3's own sensor |
| K20 | Hybrid "off-lock" -> no heating for 2 to 11 hours | open, vendor knows the cause |
| K21 | Hybrid "open window" never clears -> no heating | open, no vendor answer |

## 2. Heating when it should not

| ID | Symptom and conditions | Versions | Reports | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|---|
| K01 | "OT connection loss" shown, boiler keeps heating: 1.5 days at 15 °C setpoint with 24 °C in the room; others report full power weekly or 3 to 4 times a year. "Heat on sensor failure" was off. Power cycle or restart ends it. One reporter saw the room temperature turn to 0 during the loss | 2.2.0, 2.2.1, 2.2.2, 2.2.3.b3/b4 | 6 | acknowledged in release notes | 3.0.0 | **NO** | V02#27, V01#20, V02#32 |
| K02 | Heating mode Off, sensor failed, "keep heating on sensor failure" on: the fallback setpoint (35 or 45 °C) is still sent and the boiler fires | 2.0.1, 2.2.3 | 2 | posted one report themselves (V03#8); no fix named | not mentioned | **NO** | V01#61, V03#8 |
| K03 | CH min above 10 with heating curve: setpoint jumps between CH min and 10 while no heat is needed; one house heated 12 h at 15 °C setpoint | 2.2.1, 2.2.2 | 2 | confirmed | 2.2.3 (.b2) | **NO** | V01#29, V06#8 |
| K03 LOG | V23 (V06#8, 2.2.2): room 19.9, target 16.5 to 18, CH min 15: the setpoint alternated 10/15 with about 1200 changes an hour, the boiler's CH state with 180 to 240, between 13:00 and 17:00 | 2.2.2 | | asked about CH min, pointed to V01#29 | 2.2.3 | **NO** | V23 |
| K04 | Heating off but boiler cycles. First reporter had CH min 20 in manual mode; second (T3) had heating off by the power button and a room above target | T1 version not stated (2026-04), T3 (2026-06) | 2 | "try removing CH min"; no result reported | unknown | OPEN, treat as NO | V01#65 |
| K05 | CH min above 0 in PID keeps the boiler enabled for ever, also in a warm room | all | 6 | documented purpose of CH min; "might add an option" (2025-01) | - | INTENDED (see note 1) | V02#6, V01#42, V02#45, V01#86, V01#92 |
| K06 | Outside temperature from the boiler (message 27) works, then becomes unavailable although the raw value is still visible. Hybrid falls back to `fb-pi` and asked for CH max (50 °C) at 0.2 K room error | 3.0.0, 3.0.1.alpha; 2.2.3 fine | 6 | "will investigate" (2026-11-15) | open | **NO** | V01#91, V02#44, V01#79 |
| K07 | After a restart the long outside filter starts at 0 °C instead of the current value and needs 24 to 36 h; until then the curve asks for too hot water. Also with cloud weather sources | 3.0.0 | 4 | none | open | **NO** | V02#46, V02#64, V01#79, V02#34 |
| K08 | A single 0 °C reading of the built-in T3 sensor raised the water setpoint and started the boiler at night | not stated (2026-11) | 1 | none | open | **NO** | V02#60 |
| K09 | DS18B20 spikes of +85 and -127 °C start or stop heating | 2.2.0 to 2.2.3, T1 | 3 | confirmed, filter added | 3.0.0 | **NO** | V01#19, V01#62 |
| K10 | Hybrid: after a normal stop, five more heating cycles of 1 to 8 min although the room was 0.2 to 0.5 °C above target; they began right after a hot-water run | 3.0.0 | 1 | none | open | OPEN | V02#43 |
| K11 | PID: room at target, action "idle", but heating stays enabled with 38 °C setpoint, so the pump (125 W) runs all day | 2.2.3 | 1 | none | - | INTENDED (PID modulates, does not switch off) | V01#74 |
| K12 | Sensor lost on holiday with "keep heating" on: heats around the clock | not stated (before 2025-09) | 1 | none here; a fallback sensor was promised in 2025 (V01#2), not delivered | - | INTENDED, but see note 2 | V02#17 |
| K13 | Hot water setpoint ignored: 37 °C set, water rises to nearly CH max (60) | 3.0.0 | 1 | none | open | **NO** (cause unknown) | V02#42 |
| K14 | Hot water setpoint jumps to 80 °C on every change | first 2.2.0 upload | 1 | fixed the same day under the same version number | 2.2.0 re-upload | **NO** | V01#10 |
| K15 | Hot water Off has no effect on Ferroli Bluehelix; on Hoval the last setpoint is still sent and the boiler heats | 2.1 to 2.2.x | 3 | none | - | OPEN: message 56 is sent with DHW off (LOG V22) | V01#9, V01#47 |

Note 1: the PID floor patch changes this area for the closed firmware. The recreation should offer "off when warm" and "floor while heating" as separate things.
Note 2: S1 asks for a bounded fail-safe. The closed firmware has no time limit here.

## 3. No heating when it should

| ID | Symptom and conditions | Versions | Reports | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|---|
| K20 | Hybrid `off-lock`: hot water interrupts a heating burn before `minBurnSec`; heating then stays off (setpoint 10) for 2 to 11 h, rooms fall 1 to 2 K. `dm` sits at +50. Restart ends it | 3.0.0, 3.0.1.alpha | 7+ | **explained 2026-11-15**, see below | promised for a later 3.0.1.alpha; not out by 2026-12-28 | **NO** | V01#83, V02#51, V01#100, V06#13 |
| K21 | Hybrid "open window detected" after a small drop (22.4 -> 22.2 °C, or an air conditioner defrosting). Also when Home Assistant switches the pushed value to another room. Heating stops, the room cools, so the state did not clear for over an hour. Setpoint change and off/on do not help, restart does. No setting to disable it | 3.0.0 | 5 | none | open | **NO** | V01#98 |
| K22 | Hybrid: room correction keeps integrating while heating is off or blocked, reaches -`trimAuth` and swallows the next setpoint increase. With quick setback on, CH stayed off 11 h while the room fell from 18.2 to 16.2 °C | 3.0.0 | 2 | none | open | **NO** | V01#78 |
| K23 | Manual mode: `CHEnabled` false and setpoint 10 although a manual temperature is set | 2.1.0 to 2.2.4, 2.3.0.alpha2, 3.0.0 | 4 | none | open | **NO**. One capture had `SensorError` true, so a failed room sensor may block manual mode | V01#52, V01#76 |
| K24 | Heating curve on a heat pump: `CHState` switches at about +/-0.05 °C instead of the configured 0/+0.4, while the setpoint follows the band. On 2.2.3 off came at +0.3 | 3.0.0 | 1 | suspects the new "OTC active" bit, not the band | 3.0.1.alpha (bit disabled); reporter says OK, cause not certain | OPEN | V01#72 |
| K25 | PID starts from 10 °C after a warm period and needs 40 min or more to reach useful water temperature | 2.x, 3.0.0 | 4 | none | - | INTENDED by design, disliked | V02#22, V02#31, V01#38 |
| K26 | PID integral keeps changing while heating is off, so the next start is slow | 3.0.0 | 1 | none | open | OPEN | V01#86 |
| K27 | Heating resumes only 0.5 °C below the setpoint | 2.2 | 1 | none | - | OPEN | V01#56 |
| K28 | Constant boiler temperature: no field for the temperature | 2.2.x | 1 | confirmed | "2.2.4"; page of 3.0.0 has it (V27) | **NO** | V01#40 |
| K29 | Schedule not working; current slot skipped after restart or power cut | before 2.1; up to 2.3 | - | release notes | 2.1; 3.0.0 | **NO** | V04 |
| K30 | Hybrid on an Ideal Vogue Max: setpoint is only 2 K above the flow at ignition, the boiler cuts the flame after 5 to 15 s and minimum burn is never reached. PID on another boiler: 10 s burns every 3 min | 3.0.0 | 2 | "alpha in progress" | open | OPEN | V01#88, V01#92 |
| K31 | Hybrid stays at setpoint 10 with no flame, also with Boost; heating curve does not find the outside temperature pushed by MQTT although the Hybrid page shows it. Constant temperature and manual work | 3.0.0, T1 | 1 | "alpha in progress" | open | OPEN | V01#92 |

**K20, the vendor's explanation (V01#83):** (1) a hot-water draw during the minimum burn time counts as a short burn; (2) `dm` keeps counting during hot water and reaches +50 in a
minute or two; (3) there is no maximum lock time. To leave the lock `dm` must fall from +50 to -30 with a hot, stagnant boiler. The milder the weather, the longer it lasts.
- One user saw a lock end with `dm` still at 50 (V01#83, case 2). That matches the vendor's second exit "no more demand": the state went to `idle`.
- LOG V21 (T3, 3.0.1.alpha, `minBurnSec` 300): the second heating burn after a restart had run 248 s when hot water took over with the flame still on. The lock was there in the same sample; the hot-water run
  lasted only about 10 s. `dm` went 0 -> 50 and the lock held for the remaining 16 min of the log. The first burn (926 s) and the boiler's own pause after it caused no lock.
- A related variant: `dm` pinned at +50 while `idle` after hot water delays the next demand (V01#83, 2026-12-26).

## 4. Crashes, hangs, lost settings, network

| ID | Symptom and conditions | Versions | Reports | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|---|
| K40 | Web page and MQTT dead after editing or toggling the schedule, on the display or with many entries; restart needed | 2.2 to 2.2.4.alpha | 4 | confirmed: large JSON | 2.2.3 partly, 3.0.0 | **NO** | V02#35, V01#13, V01#54 |
| K41 | Restoring a backup that contains a schedule crashes a T3 | 2.2.3.b2 | 1 | fixed | 2.2.3 | **NO** | V01#24 |
| K42 | Settings stop being saved until restart | before 3.0.0 | - | release notes | 3.0.0 | **NO** | V04 |
| K43 | After an update the unit returns to the previous version at the next restart | 2.3.0.alpha2 | 1 | confirmed | 3.0.0 | **NO** (OTA image must be marked valid) | V02#39 |
| K44 | T1 crashes with LoadProhibited and IllegalInstruction, 1.2 to 2.3 times an hour, near BLE restarts; 3.0.0 0.65 an hour | 3.0.0, 3.0.1.alpha, T1 | 1 | none | open | **NO** | V01#99 |
| K45 | Wi-Fi lost after days, returns only after restart. Same board is stable with ESPHome | 2.2.0 to 3.0.0 | 6+ | improvements in 3.0.0; one T1 user finds it worse | partly | **NO** | V01#44, V02#30 |
| K46 | T3 unreachable several times a day; another router solved it | 2.2 | 1 | - | - | OPEN | V06#2 |
| K47 | Slow or hanging while diyless.com is down, telemetry off | 2.2.x | 1 | says only weather, telemetry and NTP go out | 3.0.0 (broker connection) | **NO** | V01#54, V02#40 |
| K48 | MQTT over TLS stops after update: certificate and host name are now checked | 3.0.0 | 3, one traced to the certificate | explained, deliberate; 2.2.3 accepted anything | - | INTENDED (the check is right; show a clear error) | V01#71 |
| K49 | Large MQTT messages dropped; HA log and JSON errors from invalid numbers | before 3.0.0 | - | release notes | 3.0.0 | **NO** | V04 |
| K50 | T2 buttons and web page dead after some hours | 2.0.1 to 2.2 | 1 | "try newer" | unknown | T2 only | V01#5 |
| K51 | T2 or T1 reboots when the boiler ignites | 2.0 to 2.2.x | 2 | interference; ferrite, distance, better supply | - | HW, but a reboot must be safe (S3) | V09#17, V09#14 |
| K52 | Update check says "something went wrong" | 2.2.x (2026-03) | 2 | closed | - | out of scope | V01#64 |
| K53 | Thermostat answers later after power-up (4.6 s instead of 1.75 s), boiler already gave up and stays in its own mode | 2.2.2, 2.2.3.b3, T1 | 1 | confirmed | 2.2.3.b4 (1.5 s) | **NO**: start OpenTherm within about 1.5 s | V01#48 |

## 5. OpenTherm link and boiler limits

| ID | Symptom and conditions | Versions | Reports | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|---|
| K60 | Link icon flickers, up to 23 % timeouts, heating works | 2.2.2 and later | 5 | display only; unsupported IDs were counted as errors. The user's log also has a reply with the wrong ID | 2.3 alphas, 3.0.0 | **NO** (count "unknown ID" as an answer) | V02#32 |
| K61 | Link lost for good until **power cycle**; restart from the web page does not help | 2.2.1 to 3.0.0 | 6 | none | open | OPEN. See note 3 | V02#50, V02#53, V02#58, V02#32 |
| K62 | Link lost, restart from the web page **does** help. One reporter fed the unit through the rear connector and cured it with decoupling capacitors there, so the supply plays a part | 2.2.x (not stated) | 2 | none | unknown | OPEN / HW | V01#41 |
| K63 | Link lost seconds after boot, never recovers in 6 days: one request every 1100 s, always unanswered | 3.0 | 1 | none | open | **NO** | V01#87 |
| K64 | No link at all: jumper left on the boiler terminals | - | 1 | asked about it | - | USER | V01#53 |
| K65 | Room setpoint and room temperature reach a heat pump with gaps of some seconds; water setpoint reads -1 at times | 2.x or 3.0 | 1 | none | open | OPEN | V01#84 |
| K66 | Modulation limit (message 14) repeated every 90 s makes a Lemax boiler jump to that power | up to 2.2.1 | 1 | confirmed | 2.2.2: option to send it only 3 times; repeating stays the default (on) | **NO** | V02#12 |
| K67 | CH max can be lowered but not raised: Viessmann reports the lowered value as its own upper limit | 2.0 to 2.2.1 | 4 | explained; considered ignoring the reported limit, capped at 80 to 85 | not mentioned | **NO** | V02#23, V01#7, V03#10 |
| K68 | Boiler ignores the modulation limit | - | 2 | some boilers do | - | boiler | V01#34, V01#88 |

Note 3, **INFERRED, worth testing**: in V02#50 the unit was last restarted on 5 September and the link failed on 25 October about 03:00, after "about 50 days". A 32-bit millisecond counter overflows after 49.7 days. The
reporter suspected the clock change the same night; both fit. Restarting the ESP32 did not help, a power cycle did, which points to the STM32 or its reset. Emulate both chips' timers across the overflow.

## 6. Sensors

| ID | Symptom and conditions | Versions | Reports | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|---|
| K70 | BLE scan finds nothing after an update; other Xiaomi models or firmware versions not found | 2.1.0 (T1), 2.x | 3 | tested with LYWSD03MMC only | unclear | OPEN | V01#8, V01#68, V02#7 |
| K71 | BLE timeout too short, sensor fault about once a day | 2.2.x | 3+ | promised a setting (2025-08) | not seen in 3.0.0 page (V27) | INTENDED value 180 s (LOG V22), users want it adjustable | V01#25, V01#33, V01#45 |
| K72 | Outside temperature by MQTT not accepted, or only after a restart | 2.2.0 to 2.2.2 | 3 | confirmed | 2.2.2 | **NO** | V01#21, V02#25 |
| K73 | Outside temperature by MQTT expires after 2 min, page says 15 | 3.0.0 | 1 | none | open | **NO** (pick one, document it) | V02#41 |
| K74 | External DS18B20 cannot be used as room sensor | up to 2.2.0 | - | release notes | 2.2.1 | **NO** | V04 |
| K75 | Missing external or outside sensor shown as 4095.9 °C | 2.x | 3 | confirmed | 3.0.0 | **NO**: raw value for "no sensor" | V02#21, V01#35 |
| K76 | DIYLESS weather source dead for months | 2.2.x (2025) | 1 | service problem | - | out of scope, but handle the loss | V01#18 |
| K77 | Built-in T3 sensor 1 to 2 °C too warm | 2.x | 3 | heat of CPU and backlight | offsets in 2.2 | HW | V02#5, V01#6, V01#2 |
| K78 | Built-in T3 sensor hangs or gives wrong readings now and then | before 3.0.0 | - | release notes | 3.0.0 | **NO** | V04 |

## 7. Wrong values on page, display or MQTT

| ID | Symptom | Versions | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|
| K80 | Broken characters in the state JSON (`temperature`, `temperatureRaw`) | 2.1.0 | confirmed | 2.2 | **NO** | V02#3 |
| K81 | HA log flooded: keys missing from JSON while the link or a sensor is down | 2.2.1 to 2.3.0.alpha2 | confirmed | 2.2.3, rest 3.0.0 | **NO**: send `null` | V02#24, V01#70 |
| K82 | BLE entities unavailable in HA on T3 | 2.x | confirmed | 3.0.0 | **NO** | V02#10 |
| K83 | T3 announced to HA as Thermostat 1 | 2.1 | confirmed | 2.2 | **NO** | V01#9, V04 |
| K84 | Exhaust temperature 256 times too high | all | will not change: the standard defines a signed integer, the boiler sends another format | - | INTENDED | V01#58, V02#18, V09#16 |
| K85 | "Flow" tile and CH setpoint show CH max instead of the current target | 3.0.0 | none | open | **NO** | V01#80, V01#89 |
| K86 | Outside tile always 0 °C: shows message 27, not the selected source | 3.0.0 | none | open | **NO** | V02#47, V02#41, V01#77 |
| K87 | 24 h statistics too high: 97 starts against about 8 by the boiler; more than 1440 min of burning a day | 3.0.0 | none | open | **NO** | V02#48, V01#78, V01#88 |
| K88 | Schedule enable flag always false (2.1.0) or reported inverted (2.2.3 betas) | 2.1.0, 2.2.3.b | patch promised for 2.1.0 | 3.0.0 has a new switch | **NO** | V10#1, V02#35 |
| K89 | Flame level stays at 60 % with the flame off (Ferroli) | 2.2 | boiler value; might show 0 | unknown | INTENDED (raw value) | V01#14 |
| K90 | Manufacturer code 255 shown in red as a fault | 3.0.0 | none | open | **NO** | V02#41, V06#13 |
| K91 | T1 page: wrong temperature on the manual tab, 0.0 on hot water | 2.2.4.alpha | none | unknown | **NO** | V01#66 |
| K92 | Manual setpoint shows .5 on the page, HA steps are 1 | 2.2.x | step of 1 is intended | - | INTENDED | V01#31 |

## 8. Display, time, setup

| ID | Symptom | Versions | Vendor | Fixed | Copy? | Source |
|---|---|---|---|---|---|---|
| K100 | First touch on a dark screen changes the value under the finger | all | known since 2024 | still "planned" | **NO** | V04, V01#30 |
| K101 | "Display off" button turns the screen on when the off timeout is 0 | 2.2.2 | confirmed | 2.2.3 | **NO** | V01#4 |
| K102 | Picture jumps sideways under CPU load, at first start in access point mode | 2.x | RGB panel without its own memory | - | HW limit; keep the LCD bus fed | V01#30, V02#5 |
| K103 | Purple haze, on delivery or after OTA | stock and ESPHome | panel should be off when idle | - | HW | V06#5, V06#7 |
| K104 | Wi-Fi list on the display shows 7 networks at most | up to 2.2.x | confirmed | 3.0.0 | **NO** | V02#20 |
| K105 | Clock not set: misspelled NTP server, no DHCP time server | up to 2.2.2 | confirmed | 2.2.3, 3.0.0 | **NO** | V01#23, V02#33 |

## 9. Hardware failures seen in reports

- Short circuit of 5 V caused by a foreign power supply; protection diodes near the USB socket failed (V02#16, V01#26).
- Permanent link loss on two boilers with board v3.3 (V02#58): the reporter suspects the OpenTherm input. No vendor answer. May be the same as K61.

## 10. Everything else (for completeness)

| Kind | Issues |
|---|---|
| Hybrid questions without a vendor answer | V01#90: `demand` with room 0.4 °C above target and trim near its limit; V02#66: water setpoint looks "like a comb" (picture only, 2026-12-27) |
| No link with a certain boiler or board | V01#101 (3.0.1.alpha, heat pump), V01#82 |
| Old bugs of T1 firmware 1.x or the open sample sketch | V09#8 (`%` in the MQTT password broke the settings page), V09#12 (Kp and Ki swapped on the page), V09#11 (heating on Wi-Fi loss, sketch), V09#1, V09#3, V09#4, V09#6, V09#15, V11 (manual setpoint back to 50 after restart, 1.6) |
| Boiler behaviour, or explained by an entry above | V02#4 (boiler reports -34 °C), V02#15, V01#15, V01#69, V03#1, V03#4, V03#11, V09#18, V01#85 (hot-water enable keeps the boiler preheating) |
| Feature requests | V01#3, 11, 12, 16, 17, 22, 27, 36, 43, 46, 49, 55, 57, 59, 60, 67, 73, 75, 81, 96, 102; V02#1, 8, 9, 11, 13, 14, 26, 28, 29, 36, 38, 52; V03#2, 3, 5, 6, 7, 9 |
| Questions, orders, warranty, site down, empty | V01#1, 32, 37, 39, 50, 51, 63, 93, 94, 97; V02#2, 19, 37, 49, 54 to 57, 59, 61 to 63, 65; V06#11 |
| ESPHome only, not the closed firmware | V06#1, 3, 4, 6, 9, 10, 12, 14; V08#1 to 12 |

Issue numbers 28 and 95 do not exist in the T1 repository. Home Assistant forum threads (V25) add two vague complaints without versions or logs; nothing usable. **Not covered:** Tweakers and Reddit, which refuse automated reading.

## 11. Lessons for our specs

1. Mode Off wins over every fallback (K02). Only frost protection may heat in Off, and the vendor documents it so.
2. Loss of the link, of a sensor or of the outside value must each end in a defined state with a time limit (K01, K06, K08).
3. A filter starts with its first real value, never with 0 (K07); 0 is never a stand-in for "no value" (K08, K75, K86).
4. Every inhibit needs an exit that does not depend on what it inhibits, plus a maximum time (K20, K21).
5. Integrators hold while their output has no effect (K22, K26).
6. One controller decides the setpoint; limits are applied last and once, so two limits cannot fight (K03).
7. Hot water is not a heating burn: neither for cycle protection nor for statistics (K20, K87).
